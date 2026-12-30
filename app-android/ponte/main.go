// Ponte é o Tailscale de dentro do app do Sabiá: entra na rede Tailscale sem
// VPN e sem o app do Tailscale, e repassa http://127.0.0.1:porta para o
// controlador. Ela vive só enquanto o app está em uso.
//
// O app conversa com ela pela entrada e pela saída padrão:
//
//	saída:   "porta N", "estado NOME", "entrar URL", "erro MENSAGEM"
//	entrada: "rede" (o celular mudou de rede); fechar a entrada encerra.
package main

import (
	"bufio"
	"context"
	"crypto/subtle"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"net/http/httputil"
	"net/netip"
	"net/url"
	"os"
	"strconv"
	"strings"
	"sync"
	"time"

	"tailscale.com/client/local"
	"tailscale.com/envknob"
	"tailscale.com/net/dnscache"
	"tailscale.com/tsnet"

	// Faz o Tailscale funcionar como programa dentro de um app Android:
	// lista de redes, nomes (DNS) e certificados sem precisar do Java.
	_ "tailscale.com/feature/androidbin"
)

// cookieDoApp prova que o pedido veio do app. Qualquer outro app do celular
// alcança o 127.0.0.1, mas não sabe a chave.
const cookieDoApp = "sabia_app"

type ajustes struct {
	pasta    string // onde ficam as chaves deste aparelho na rede Tailscale
	nome     string // como ele aparece no painel do Tailscale
	destino  string // endereço (ou nome) do Sabiá na rede Tailscale
	porta    int    // porta preferida no próprio celular
	chave    string // valor esperado no cookie do app
	controle string // servidor de controle; só os testes mudam
}

func main() {
	var a ajustes
	flag.StringVar(&a.pasta, "pasta", "", "onde guardar as chaves")
	flag.StringVar(&a.nome, "nome", "sabia-app", "nome no painel do Tailscale")
	flag.StringVar(&a.destino, "destino", "", "endereço do Sabiá no Tailscale")
	flag.IntVar(&a.porta, "porta", 0, "porta no 127.0.0.1")
	flag.StringVar(&a.controle, "controle", "", "servidor de controle (testes)")
	flag.Parse()
	a.chave = os.Getenv("SABIA_CHAVE")

	preparar()
	if err := rodar(context.Background(), a, os.Stdin, os.Stdout); err != nil {
		fmt.Printf("erro %s\n", umaLinha(err.Error()))
		os.Exit(1)
	}
}

// preparar ajusta o que vale para o programa inteiro.
func preparar() {
	envknob.SetNoLogsNoSupport() // não manda os registros para a Tailscale
	// O Tailscale tem um resolvedor de nomes próprio, que no Android não acha
	// os servidores DNS. Manda ele usar o mesmo caminho do resto do programa.
	if net.DefaultResolver.Dial != nil {
		f := dnscache.Get().Forward
		f.PreferGo, f.Dial = true, net.DefaultResolver.Dial
	}
}

// rodar atende até a entrada fechar ou o contexto acabar.
func rodar(ctx context.Context, a ajustes, entrada io.Reader, saida io.Writer) error {
	if a.pasta == "" || a.destino == "" || a.chave == "" {
		return errors.New("faltam a pasta, o destino ou a chave")
	}
	ctx, parar := context.WithCancel(ctx)
	defer parar()

	var trava sync.Mutex
	diz := func(formato string, v ...any) {
		trava.Lock()
		defer trava.Unlock()
		fmt.Fprintf(saida, formato+"\n", v...)
	}

	ouvinte, err := net.Listen("tcp", "127.0.0.1:"+strconv.Itoa(a.porta))
	if err != nil && a.porta != 0 {
		ouvinte, err = net.Listen("tcp", "127.0.0.1:0") // outro app usa a porta
	}
	if err != nil {
		return err
	}
	defer ouvinte.Close()

	no := &tsnet.Server{
		Dir:        a.pasta,
		Hostname:   a.nome,
		ControlURL: a.controle,
		Logf:       log.Printf,
		UserLogf:   log.Printf,
	}
	defer no.Close()
	if err := no.Start(); err != nil {
		return err
	}
	lc, err := no.LocalClient()
	if err != nil {
		return err
	}

	servidor := &http.Server{Handler: repasse(no, lc, a), ReadHeaderTimeout: 10 * time.Second}
	go servidor.Serve(ouvinte)
	defer servidor.Close()
	diz("porta %d", ouvinte.Addr().(*net.TCPAddr).Port)

	go func() { // avisos do app; o fim da entrada é o app fechando
		defer parar()
		linhas := bufio.NewScanner(entrada)
		for linhas.Scan() {
			if linhas.Text() == "rede" {
				if m, ok := no.Sys().NetMon.GetOK(); ok {
					m.InjectEvent()
				}
			}
		}
	}()

	var estado, entrar string
	var vigia vigiaDaEntrada
	tique := time.NewTicker(500 * time.Millisecond)
	defer tique.Stop()
	for {
		if st, err := lc.StatusWithoutPeers(ctx); err == nil {
			if st.BackendState != estado {
				estado = st.BackendState
				diz("estado %s", estado)
			}
			if st.AuthURL != "" && st.AuthURL != entrar {
				entrar = st.AuthURL
				diz("entrar %s", entrar)
			}
			// A chave do aparelho venceu: aí o endereço de entrada não vem sozinho.
			if vigia.devePedir(st.BackendState, st.AuthURL, time.Now()) {
				if err := lc.StartLoginInteractive(ctx); err != nil {
					log.Printf("pedir a entrada: %v", err)
				}
			}
		} else if ctx.Err() == nil {
			log.Printf("estado: %v", err)
		}
		select {
		case <-ctx.Done():
			return nil
		case <-tique.C:
		}
	}
}

const esperaPelaEntrada = 30 * time.Second

// vigiaDaEntrada decide quando pedir de novo o endereço para entrar na conta.
// Logo depois de a pessoa entrar, o Tailscale apaga o endereço antes de sair de
// NeedsLogin; pedir nessa hora recomeçaria o login. Por isso o prazo conta da
// última vez em que havia endereço (ou outro estado).
type vigiaDaEntrada struct {
	desde time.Time
}

func (v *vigiaDaEntrada) devePedir(estado, endereco string, agora time.Time) bool {
	if estado != "NeedsLogin" || endereco != "" || v.desde.IsZero() {
		v.desde = agora
		return false
	}
	if agora.Sub(v.desde) < esperaPelaEntrada {
		return false
	}
	v.desde = agora
	return true
}

// repasse leva os pedidos do app até o controlador, pela rede Tailscale.
func repasse(no *tsnet.Server, lc *local.Client, a ajustes) http.Handler {
	destino, porta, err := net.SplitHostPort(a.destino)
	if err != nil {
		destino, porta = a.destino, "80"
	}
	ligar := func(ctx context.Context, rede, _ string) (net.Conn, error) {
		ctx, cancelar := context.WithTimeout(ctx, 20*time.Second)
		defer cancelar()
		ip, err := aparelho(ctx, lc, destino)
		if err != nil {
			return nil, err
		}
		return no.Dial(ctx, rede, net.JoinHostPort(ip.String(), porta))
	}
	proxy := &httputil.ReverseProxy{
		Rewrite: func(r *httputil.ProxyRequest) {
			r.SetURL(&url.URL{Scheme: "http", Host: net.JoinHostPort(destino, porta)})
			semCookieDoApp(r.Out)
		},
		Transport: &http.Transport{
			DialContext:        ligar,
			DisableKeepAlives:  true, // a porta de entrada atende poucas conexões
			MaxConnsPerHost:    3,
			DisableCompression: true,
		},
		ErrorHandler: func(w http.ResponseWriter, r *http.Request, err error) {
			log.Printf("repasse %s %s: %v", r.Method, r.URL.Path, err)
			http.Error(w, "O Tailscale do app não alcançou o Sabiá: "+err.Error(), http.StatusBadGateway)
		},
	}
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		c, err := r.Cookie(cookieDoApp)
		if err != nil || subtle.ConstantTimeCompare([]byte(c.Value), []byte(a.chave)) != 1 {
			http.Error(w, "só o app do Sabiá entra por aqui", http.StatusForbidden)
			return
		}
		proxy.ServeHTTP(w, r)
	})
}

// aparelho devolve o IP Tailscale do destino. Só vale aparelho da própria rede:
// um número digitado errado não pode levar a senha da página para outro lugar.
func aparelho(ctx context.Context, lc *local.Client, destino string) (netip.Addr, error) {
	st, err := lc.Status(ctx)
	if err != nil {
		return netip.Addr{}, err
	}
	if st.BackendState != "Running" {
		return netip.Addr{}, errors.New("o Tailscale ainda está conectando")
	}
	for _, p := range st.Peer {
		if len(p.TailscaleIPs) == 0 {
			continue
		}
		nome := strings.TrimSuffix(p.DNSName, ".")
		curto, _, _ := strings.Cut(nome, ".")
		if strings.EqualFold(destino, nome) || strings.EqualFold(destino, curto) || strings.EqualFold(destino, p.HostName) {
			return p.TailscaleIPs[0], nil
		}
		for _, ip := range p.TailscaleIPs {
			if ip.String() == destino {
				return ip, nil
			}
		}
	}
	return netip.Addr{}, fmt.Errorf("%s não é um aparelho da sua rede Tailscale", destino)
}

// semCookieDoApp tira o cookie do app antes de o pedido seguir.
func semCookieDoApp(r *http.Request) {
	cookies := r.Cookies()
	r.Header.Del("Cookie")
	for _, c := range cookies {
		if c.Name != cookieDoApp {
			r.AddCookie(c)
		}
	}
}

func umaLinha(s string) string {
	return strings.Join(strings.Fields(s), " ")
}
