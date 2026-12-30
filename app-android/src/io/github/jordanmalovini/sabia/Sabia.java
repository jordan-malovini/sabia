package io.github.jordanmalovini.sabia;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

// A parte do app que não depende do Android: endereços e a "batida na porta"
// do controlador. É testada no computador (test/TesteSabia.java).
final class Sabia {
  private static final Pattern ENDERECO = Pattern.compile("[A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?(:[0-9]{1,5})?");
  private static final Pattern IP_DO_CONTROLADOR = Pattern.compile("\"ip\"\\s*:\\s*\"((?:[0-9]{1,3}\\.){3}[0-9]{1,3})\"");
  private static final Pattern MODO_AP = Pattern.compile("\"modoAp\"\\s*:\\s*true");
  private static final Pattern NOME_DO_ARQUIVO = Pattern.compile("filename=\"?([^\";]+)\"?");
  private static final int MAXIMO_BYTES = 5 * 1024 * 1024;

  /** Resposta de um controlador encontrado. */
  static final class Resposta {
    final String ipDeCasa;  // IP dele na rede de casa, ou null

    Resposta(String ipDeCasa) {
      this.ipDeCasa = ipDeCasa;
    }
  }

  private Sabia() {}

  /**
   * Deixa o que a pessoa digitou ("http://100.1.2.3/ ", "sabia.local") só com
   * o endereço. Devolve "" se não der para usar.
   */
  static String normalizar(String texto) {
    if (texto == null) return "";
    String s = texto.trim();
    int esquema = s.indexOf("://");
    if (esquema >= 0) s = s.substring(esquema + 3);
    int barra = s.indexOf('/');
    if (barra >= 0) s = s.substring(0, barra);
    s = s.replace(',', '.').replace(" ", "");  // teclado de números troca o ponto pela vírgula
    if (s.endsWith(":80")) s = s.substring(0, s.length() - 3);
    return ENDERECO.matcher(s).matches() ? s : "";
  }

  static String url(String endereco) {
    return "http://" + endereco + "/";
  }

  /** O IP de casa que o controlador informa, ou null se ele estiver só na rede própria. */
  static String ipDeCasa(String estado) {
    if (MODO_AP.matcher(estado).find()) return null;
    Matcher m = IP_DO_CONTROLADOR.matcher(estado);
    if (!m.find() || m.group(1).equals("0.0.0.0")) return null;
    return m.group(1);
  }

  /** É a resposta de /api/estado do Sabiá, e não de outro aparelho no mesmo endereço? */
  static boolean pareceSabia(String estado) {
    return estado.contains("\"versao\"") && estado.contains("\"setores\"") && estado.contains("\"sistema\"");
  }

  /** Nome que o controlador sugere no cabeçalho Content-Disposition. */
  static String nomeDoArquivo(String cabecalho, String padrao) {
    if (cabecalho == null) return padrao;
    Matcher m = NOME_DO_ARQUIVO.matcher(cabecalho);
    if (!m.find()) return padrao;
    String nome = m.group(1).replaceAll("[\\\\/:*?\"<>|]", "-").trim();
    return nome.isEmpty() ? padrao : nome;
  }

  /** Pergunta o estado ao endereço. null se não responder como o Sabiá. */
  static Resposta sondar(String endereco, String cookie, int conexaoMs, int leituraMs) {
    try {
      String corpo = new String(baixar(url(endereco) + "api/estado", cookie, conexaoMs, leituraMs), "UTF-8");
      return pareceSabia(corpo) ? new Resposta(ipDeCasa(corpo)) : null;
    } catch (IOException e) {
      return null;
    } catch (RuntimeException e) {  // endereço que o Java não aceita, permissão negada...
      return null;
    }
  }

  static byte[] baixar(String endereco, String cookie, int conexaoMs, int leituraMs) throws IOException {
    HttpURLConnection http = (HttpURLConnection) new URL(endereco).openConnection();
    try {
      http.setConnectTimeout(conexaoMs);
      http.setReadTimeout(leituraMs);
      http.setUseCaches(false);
      http.setInstanceFollowRedirects(false);
      if (cookie != null) http.setRequestProperty("Cookie", cookie);
      if (http.getResponseCode() != 200) throw new IOException("HTTP " + http.getResponseCode());
      InputStream entrada = http.getInputStream();
      try {
        ByteArrayOutputStream saida = new ByteArrayOutputStream();
        byte[] bloco = new byte[4096];
        int n;
        while ((n = entrada.read(bloco)) > 0) {
          saida.write(bloco, 0, n);
          if (saida.size() > MAXIMO_BYTES) throw new IOException("resposta grande demais");
        }
        return saida.toByteArray();
      } finally {
        entrada.close();
      }
    } finally {
      http.disconnect();
    }
  }
}
