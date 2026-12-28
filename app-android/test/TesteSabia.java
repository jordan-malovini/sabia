package io.github.jordanmalovini.sabia;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpHandler;
import com.sun.net.httpserver.HttpServer;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public final class TesteSabia {
  private static int falhas = 0;

  private static void igual(String nome, Object esperado, Object veio) {
    if (esperado == null ? veio == null : esperado.equals(veio)) {
      System.out.println("ok    " + nome);
    } else {
      falhas++;
      System.out.println("FALHA " + nome + ": esperado " + esperado + ", veio " + veio);
    }
  }

  private static final String ESTADO =
      "{\"versao\":\"0.4.0\",\"sistema\":{\"wifi\":true,\"ip\":\"192.168.1.50\",\"modoAp\":false,"
          + "\"cartaoSd\":{\"ok\":true}},\"setores\":[]}";

  private static void responder(HttpExchange h, int status, String corpo) throws IOException {
    byte[] b = corpo.getBytes("UTF-8");
    h.sendResponseHeaders(status, b.length);
    OutputStream o = h.getResponseBody();
    o.write(b);
    o.close();
  }

  public static void main(String[] args) throws Exception {
    igual("endereço limpo", "100.90.1.2", Sabia.normalizar(" http://100.90.1.2/ "));
    igual("porta 80 sai", "100.90.1.2", Sabia.normalizar("100.90.1.2:80"));
    igual("outra porta fica", "localhost:8180", Sabia.normalizar("localhost:8180"));
    igual("nome na rede", "sabia.local", Sabia.normalizar("sabia.local/"));
    igual("vírgula do teclado", "192.168.1.50", Sabia.normalizar("192,168,1,50"));
    igual("lixo", "", Sabia.normalizar("meu sabiá?"));
    igual("vazio", "", Sabia.normalizar(""));
    igual("usuário@host não passa", "", Sabia.normalizar("admin@10.0.0.1"));

    igual("IP de casa", "192.168.1.50", Sabia.ipDeCasa(ESTADO));
    igual("na rede própria não guarda", null, Sabia.ipDeCasa(ESTADO.replace("\"modoAp\":false", "\"modoAp\":true")));
    igual("é o Sabiá", true, Sabia.pareceSabia(ESTADO));
    igual("roteador não é", false, Sabia.pareceSabia("<html>Login do roteador</html>"));

    igual("nome do CSV", "sabia-chuva-7d.csv",
        Sabia.nomeDoArquivo("attachment; filename=\"sabia-chuva-7d.csv\"", "x.csv"));
    igual("nome sem caminho", "..-..-a.csv", Sabia.nomeDoArquivo("attachment; filename=\"../../a.csv\"", "x.csv"));
    igual("sem cabeçalho", "x.csv", Sabia.nomeDoArquivo(null, "x.csv"));

    HttpServer servidor = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
    servidor.createContext("/api/estado", new HttpHandler() {
      @Override
      public void handle(HttpExchange h) throws IOException {
        responder(h, 200, ESTADO);
      }
    });
    servidor.createContext("/outro/api/estado", new HttpHandler() {
      @Override
      public void handle(HttpExchange h) throws IOException {
        responder(h, 200, "{\"ok\":true}");
      }
    });
    servidor.createContext("/api/csv", new HttpHandler() {
      @Override
      public void handle(HttpExchange h) throws IOException {
        String cookie = h.getRequestHeaders().getFirst("Cookie");
        responder(h, "sabia=abc".equals(cookie) ? 200 : 401, "a;b\r\n");
      }
    });
    servidor.start();
    String aqui = "127.0.0.1:" + servidor.getAddress().getPort();
    try {
      Sabia.Resposta r = Sabia.sondar(aqui, null, 2000, 2000);
      igual("sonda acha", true, r != null);
      igual("sonda aprende o IP", "192.168.1.50", r == null ? null : r.ipDeCasa);
      igual("baixa com o cookie", "a;b\r\n",
          new String(Sabia.baixar(Sabia.url(aqui) + "api/csv", "sabia=abc", 2000, 2000), "UTF-8"));
      String erro = null;
      try {
        Sabia.baixar(Sabia.url(aqui) + "api/csv", null, 2000, 2000);
      } catch (IOException e) {
        erro = e.getMessage();
      }
      igual("sem cookie dá erro", "HTTP 401", erro);
    } finally {
      servidor.stop(0);
    }
    igual("ninguém no endereço", null, Sabia.sondar(aqui, null, 500, 500));

    testarTunel();
    testarPonteDeVerdade(System.getenv("PONTE"));

    System.out.println("falhas: " + falhas);
    System.exit(falhas == 0 ? 0 : 1);
  }

  // Uma ponte de mentira (um script) que fala a mesma língua da de verdade.
  private static Tunel ponteDeMentira(String roteiro) throws IOException {
    File arquivo = File.createTempFile("ponte", ".sh");
    arquivo.deleteOnExit();
    FileOutputStream saida = new FileOutputStream(arquivo);
    saida.write(roteiro.getBytes("UTF-8"));
    saida.close();
    return new Tunel(Arrays.asList("/bin/sh", arquivo.getPath()), new HashMap<String, String>());
  }

  private interface Condicao {
    boolean vale();
  }

  private static void esperar(Condicao c) throws InterruptedException {
    long fim = System.currentTimeMillis() + 20000;
    while (!c.vale() && System.currentTimeMillis() < fim) Thread.sleep(50);
  }

  private static void testarTunel() throws Exception {
    final Tunel t = ponteDeMentira("echo 'porta 47821'\n"
        + "echo 'estado NeedsLogin'\n"
        + "echo 'entrar https://login.tailscale.com/a/abc123'\n"
        + "echo 'go to: https://login.tailscale.com/a/abc123' >&2\n"
        + "read aviso && echo \"estado Running\"\n"
        + "echo \"aviso recebido: $aviso\" >&2\n"
        + "cat >/dev/null\n");
    esperar(new Condicao() {
      public boolean vale() {
        return t.entrar() != null && t.detalhes().contains("go to:");
      }
    });
    igual("ponte: porta", 47821, t.porta());
    igual("ponte: estado", "NeedsLogin", t.estado());
    igual("ponte: endereço para entrar", "https://login.tailscale.com/a/abc123", t.entrar());
    igual("ponte: o endereço não vai para o registro", false, t.detalhes().contains("abc123"));
    t.avisarRede();
    esperar(new Condicao() {
      public boolean vale() {
        return t.estado().equals("Running") && t.detalhes().contains("aviso recebido");
      }
    });
    igual("ponte: recebeu o aviso de rede", true, t.detalhes().contains("aviso recebido: rede"));
    igual("ponte: entrou", null, t.entrar());
    igual("ponte: viva", true, t.vivo());
    t.parar();
    esperar(new Condicao() {
      public boolean vale() {
        return !t.vivo();
      }
    });
    igual("ponte: sai quando a entrada fecha", false, t.vivo());

    Tunel teimosa = ponteDeMentira("exec sleep 60\n");
    long antes = System.currentTimeMillis();
    teimosa.pararEEsperar();
    igual("ponte teimosa é morta", false, teimosa.vivo());
    igual("ponte teimosa: sem demorar", true, System.currentTimeMillis() - antes < 6000);

    final Tunel quebrada = ponteDeMentira("echo 'erro sem rede'\nexit 1\n");
    esperar(new Condicao() {
      public boolean vale() {
        return !quebrada.vivo();
      }
    });
    igual("ponte quebrada: diz o motivo", "sem rede", quebrada.erro());
  }

  // Com a ponte compilada para este computador (PONTE=caminho), confere que os
  // dois lados se entendem. O servidor de controle aponta para lugar nenhum.
  private static void testarPonteDeVerdade(String programa) throws Exception {
    if (programa == null) {
      System.out.println("aviso ponte de verdade não testada (sem PONTE)");
      return;
    }
    File pasta = File.createTempFile("ponte", "");
    pasta.delete();
    pasta.mkdirs();
    List<String> comando = new ArrayList<String>(Arrays.asList(programa, "-pasta", pasta.getPath(),
        "-destino", "100.64.0.1", "-controle", "http://127.0.0.1:9", "-porta", "0"));
    Map<String, String> ambiente = new HashMap<String, String>();
    ambiente.put("SABIA_CHAVE", "segredo");
    final Tunel t = new Tunel(comando, ambiente);
    esperar(new Condicao() {
      public boolean vale() {
        return t.porta() > 0 && !t.estado().isEmpty();
      }
    });
    igual("ponte de verdade: abriu a porta", true, t.porta() > 0);
    igual("ponte de verdade: disse o estado", false, t.estado().isEmpty());
    String aqui = "127.0.0.1:" + t.porta();
    String erro = null;
    try {
      Sabia.baixar(Sabia.url(aqui), null, 2000, 2000);
    } catch (IOException e) {
      erro = e.getMessage();
    }
    igual("ponte de verdade: sem a chave não passa", "HTTP 403", erro);
    t.avisarRede();
    Thread.sleep(1000);
    igual("ponte de verdade: aguenta o aviso de rede", true, t.vivo());
    long antes = System.currentTimeMillis();
    t.pararEEsperar();
    igual("ponte de verdade: sai sozinha", true, System.currentTimeMillis() - antes < 3000);
    if (falhas > 0) System.out.println(t.detalhes());
  }
}
