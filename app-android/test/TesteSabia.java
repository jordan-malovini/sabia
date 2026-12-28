package io.github.jordanmalovini.sabia;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpHandler;
import com.sun.net.httpserver.HttpServer;

import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;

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
      Sabia.Resposta r = Sabia.sondar(aqui, 2000, 2000);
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
    igual("ninguém no endereço", null, Sabia.sondar(aqui, 500, 500));

    System.out.println("falhas: " + falhas);
    System.exit(falhas == 0 ? 0 : 1);
  }
}
