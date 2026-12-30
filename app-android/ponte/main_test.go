package main

// Monta uma rede Tailscale de mentira no próprio computador (servidor de
// controle e retransmissor locais), com um aparelho fazendo o papel do Sabiá,
// e percorre o caminho do app: entrar na conta, pedir a página e fechar.

import (
	"bufio"
	"context"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"tailscale.com/net/netns"
	"tailscale.com/tsnet"
	"tailscale.com/tstest/integration"
	"tailscale.com/tstest/integration/testcontrol"
	"tailscale.com/types/logger"
)

func TestPonteDePontaAPonta(t *testing.T) {
	preparar()
	netns.SetEnabled(false) // os endereços são todos deste computador
	t.Cleanup(func() { netns.SetEnabled(true) })

	controle := &testcontrol.Server{
		DERPMap:     integration.RunDERPAndSTUN(t, logger.Discard, "127.0.0.1"),
		RequireAuth: true,
		Logf:        logger.Discard,
	}
	controle.HTTPTestServer = httptest.NewUnstartedServer(controle)
	controle.HTTPTestServer.Start()
	t.Cleanup(controle.HTTPTestServer.Close)
	endereco := controle.HTTPTestServer.URL

	ctx, cancelar := context.WithTimeout(context.Background(), 2*time.Minute)
	t.Cleanup(cancelar)

	// O "Sabiá": outro aparelho da rede, respondendo na porta 80.
	sabia := &tsnet.Server{Dir: t.TempDir(), Hostname: "sabia-porta", ControlURL: endereco, Logf: logger.Discard, UserLogf: logger.Discard}
	t.Cleanup(func() { sabia.Close() })
	lc, err := sabia.LocalClient()
	if err != nil {
		t.Fatal(err)
	}
	go func() { // faz o "entrar" dele
		for ctx.Err() == nil {
			if st, err := lc.StatusWithoutPeers(ctx); err == nil && st.AuthURL != "" {
				controle.CompleteAuth(st.AuthURL)
				return
			}
			time.Sleep(100 * time.Millisecond)
		}
	}()
	st, err := sabia.Up(ctx)
	if err != nil {
		t.Fatal(err)
	}
	ipDoSabia := st.TailscaleIPs[0].String()
	ouvinte, err := sabia.Listen("tcp", ":80")
	if err != nil {
		t.Fatal(err)
	}
	go http.Serve(ouvinte, http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		corpo, _ := io.ReadAll(r.Body)
		fmt.Fprintf(w, "%s %s|%s|%s", r.Method, r.URL.Path, r.Header.Get("Cookie"), corpo)
	}))

	app := abrirApp(t, ctx, ajustes{pasta: t.TempDir(), nome: "sabia-app", destino: ipDoSabia, chave: "segredo", controle: endereco})
	porta := app.esperar("porta ")
	entrar := app.esperar("entrar ")
	if !controle.CompleteAuth(entrar) {
		t.Fatalf("o controle não reconheceu o endereço de entrada %q", entrar)
	}
	app.esperar("estado Running")
	base := "http://127.0.0.1:" + porta

	if codigo, _ := pedir(t, "GET", base+"/api/estado", "", ""); codigo != http.StatusForbidden {
		t.Errorf("sem a chave do app: código %d, esperado 403", codigo)
	}
	if codigo, _ := pedir(t, "GET", base+"/api/estado", "sabia_app=errada", ""); codigo != http.StatusForbidden {
		t.Errorf("com a chave errada: código %d, esperado 403", codigo)
	}

	// O primeiro pedido espera as duas pontas se acharem.
	quer := "GET /api/estado|sabia=abc|"
	ateResponder(t, base+"/api/estado", "sabia_app=segredo; sabia=abc", quer)

	codigo, corpo := pedir(t, "POST", base+"/api/comando", "sabia=abc; sabia_app=segredo", "parar")
	if codigo != http.StatusOK || corpo != "POST /api/comando|sabia=abc|parar" {
		t.Errorf("envio: código %d, corpo %q", codigo, corpo)
	}

	// Corpo grande, como o de um firmware novo.
	grande := strings.Repeat("x", 2<<20)
	codigo, corpo = pedir(t, "POST", base+"/api/firmware", "sabia_app=segredo", grande)
	if codigo != http.StatusOK || corpo != "POST /api/firmware||"+grande {
		t.Errorf("envio grande: código %d, %d bytes de volta", codigo, len(corpo))
	}

	// Celular trocou de rede.
	fmt.Fprintln(app.entrada, "rede")
	ateResponder(t, base+"/api/estado", "sabia_app=segredo", "GET /api/estado||")

	app.fechar()

	// Abrindo de novo, já não pede para entrar; e o nome também serve de destino.
	outra := abrirApp(t, ctx, ajustes{pasta: app.a.pasta, nome: "sabia-app", destino: "sabia-porta", porta: 0, chave: "segredo", controle: endereco})
	porta = outra.esperar("porta ")
	outra.esperar("estado Running")
	if outra.viuEntrar {
		t.Error("pediu para entrar de novo")
	}
	ateResponder(t, "http://127.0.0.1:"+porta+"/", "sabia_app=segredo", "GET /||")
	outra.fechar()

	// Endereço que não é da rede: não sai pedido nenhum para fora.
	errado := abrirApp(t, ctx, ajustes{pasta: app.a.pasta, nome: "sabia-app", destino: "100.99.99.99", chave: "segredo", controle: endereco})
	porta = errado.esperar("porta ")
	errado.esperar("estado Running")
	codigo, corpo = pedir(t, "GET", "http://127.0.0.1:"+porta+"/", "sabia_app=segredo", "")
	if codigo != http.StatusBadGateway || !strings.Contains(corpo, "não é um aparelho") {
		t.Errorf("endereço errado: código %d, %q", codigo, corpo)
	}
	errado.fechar()
}

func TestVigiaDaEntrada(t *testing.T) {
	const url = "https://login.tailscale.com/a/1"
	passos := []struct {
		segundo          int
		estado, endereco string
		pede             bool
	}{
		{0, "NeedsLogin", "", false}, // acabou de ligar: o endereço ainda vem
		{1, "NeedsLogin", url, false},
		{200, "NeedsLogin", url, false}, // a pessoa demorou no navegador
		{201, "NeedsLogin", "", false},  // entrou, mas a rede ainda não veio
		{229, "NeedsLogin", "", false},
		{229, "Starting", "", false},
		{999, "Running", "", false},
		{1000, "NeedsLogin", "", false}, // a chave venceu
		{1028, "NeedsLogin", "", false},
		{1029, "NeedsLogin", "", true},
		{1030, "NeedsLogin", "", false},
	}
	inicio := time.Now()
	var vigia vigiaDaEntrada
	for _, p := range passos {
		agora := inicio.Add(time.Duration(p.segundo) * time.Second)
		if pede := vigia.devePedir(p.estado, p.endereco, agora); pede != p.pede {
			t.Errorf("aos %d s (%s %q): pediu=%v, esperado %v", p.segundo, p.estado, p.endereco, pede, p.pede)
		}
	}
}

// appDeMentira é o lado do app: lê o que a ponte diz e escreve para ela.
type appDeMentira struct {
	t         *testing.T
	a         ajustes
	entrada   *io.PipeWriter
	linhas    chan string
	fim       chan error
	viuEntrar bool
}

func abrirApp(t *testing.T, ctx context.Context, a ajustes) *appDeMentira {
	entradaL, entradaE := io.Pipe()
	saidaL, saidaE := io.Pipe()
	app := &appDeMentira{t: t, a: a, entrada: entradaE, linhas: make(chan string, 100), fim: make(chan error, 1)}
	go func() {
		app.fim <- rodar(ctx, a, entradaL, saidaE)
		saidaE.Close()
	}()
	go func() {
		leitor := bufio.NewScanner(saidaL)
		for leitor.Scan() {
			app.linhas <- leitor.Text()
		}
		close(app.linhas)
	}()
	return app
}

// esperar lê até a linha que começa com o prefixo e devolve o resto dela.
func (app *appDeMentira) esperar(prefixo string) string {
	app.t.Helper()
	limite := time.After(45 * time.Second)
	for {
		select {
		case linha, aberta := <-app.linhas:
			if !aberta {
				app.t.Fatalf("a ponte parou antes de dizer %q: %v", prefixo, <-app.fim)
			}
			app.t.Log("ponte:", linha)
			if strings.HasPrefix(linha, "entrar ") {
				app.viuEntrar = true
			}
			if strings.HasPrefix(linha, prefixo) {
				return strings.TrimPrefix(linha, prefixo)
			}
		case <-limite:
			app.t.Fatalf("a ponte não disse %q", prefixo)
		}
	}
}

func (app *appDeMentira) fechar() {
	app.t.Helper()
	app.entrada.Close()
	select {
	case err := <-app.fim:
		if err != nil {
			app.t.Errorf("ao fechar: %v", err)
		}
	case <-time.After(30 * time.Second):
		app.t.Fatal("a ponte não parou quando o app fechou a entrada")
	}
}

func pedir(t *testing.T, metodo, endereco, cookie, corpo string) (int, string) {
	t.Helper()
	p, err := http.NewRequest(metodo, endereco, strings.NewReader(corpo))
	if err != nil {
		t.Fatal(err)
	}
	if cookie != "" {
		p.Header.Set("Cookie", cookie)
	}
	r, err := (&http.Client{Timeout: 30 * time.Second}).Do(p)
	if err != nil {
		return 0, err.Error()
	}
	defer r.Body.Close()
	b, _ := io.ReadAll(r.Body)
	return r.StatusCode, string(b)
}

func ateResponder(t *testing.T, endereco, cookie, quer string) {
	t.Helper()
	var codigo int
	var corpo string
	for limite := time.Now().Add(45 * time.Second); time.Now().Before(limite); time.Sleep(time.Second) {
		codigo, corpo = pedir(t, "GET", endereco, cookie, "")
		if codigo == http.StatusOK {
			break
		}
	}
	if codigo != http.StatusOK || corpo != quer {
		t.Fatalf("%s: código %d, corpo %q; esperado %q", endereco, codigo, corpo, quer)
	}
}
