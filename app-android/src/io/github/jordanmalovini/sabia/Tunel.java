package io.github.jordanmalovini.sabia;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.util.ArrayDeque;
import java.util.List;
import java.util.Map;

/**
 * A ponte (o Tailscale de dentro do app, em app-android/ponte) roda como um
 * processo à parte. Esta classe liga, lê o que ele diz e desliga. Não depende
 * do Android: é testada no computador (test/TesteSabia.java).
 */
final class Tunel {
  private static final int MAXIMO_DE_LINHAS = 300;

  private final Process processo;
  private final Thread leitor;
  private final ArrayDeque<String> registro = new ArrayDeque<String>();
  private volatile int porta;            // porta no 127.0.0.1, 0 enquanto não abre
  private volatile String estado = "";   // "NeedsLogin", "Running"...
  private volatile String entrar;        // endereço para entrar na conta
  private volatile String erro;
  private volatile boolean parando;

  Tunel(List<String> comando, Map<String, String> ambiente) throws IOException {
    ProcessBuilder montagem = new ProcessBuilder(comando);
    montagem.environment().putAll(ambiente);
    processo = montagem.start();
    leitor = ler(processo.getInputStream(), true);
    ler(processo.getErrorStream(), false);  // sem ler, o processo trava quando o cano enche
  }

  private Thread ler(final InputStream origem, final boolean conversa) {
    Thread t = new Thread(new Runnable() {
      @Override
      public void run() {
        try {
          BufferedReader linhas = new BufferedReader(new InputStreamReader(origem, "UTF-8"));
          for (String linha = linhas.readLine(); linha != null; linha = linhas.readLine()) {
            if (conversa) entender(linha);
            else registrar(linha);
          }
        } catch (IOException e) {
          registrar("leitura interrompida: " + e.getMessage());
        }
      }
    });
    t.setDaemon(true);
    t.start();
    return t;
  }

  private void entender(String linha) {
    int espaco = linha.indexOf(' ');
    String palavra = espaco < 0 ? linha : linha.substring(0, espaco);
    String resto = espaco < 0 ? "" : linha.substring(espaco + 1);
    if (palavra.equals("entrar")) {  // o endereço é pessoal: não vai para o registro
      entrar = resto;
      registrar("pediu para entrar na conta");
      return;
    }
    registrar(linha);
    if (palavra.equals("porta")) {
      try {
        porta = Integer.parseInt(resto);
      } catch (NumberFormatException e) {
        erro = "resposta estranha: " + linha;
      }
    } else if (palavra.equals("estado")) {
      if (resto.equals("Running")) entrar = null;
      estado = resto;
    } else if (palavra.equals("erro")) {
      erro = resto;
    }
  }

  private void registrar(String linha) {
    String limpa = linha.replaceAll("https?://\\S*/a/\\S+", "https://.../a/...");
    synchronized (registro) {
      registro.addLast(limpa);
      if (registro.size() > MAXIMO_DE_LINHAS) registro.removeFirst();
    }
  }

  int porta() {
    return porta;
  }

  String estado() {
    return estado;
  }

  String entrar() {
    return entrar;
  }

  /** Por que parou, se ele disse. */
  String erro() {
    if (!vivo()) esperarLeitura();
    return erro;
  }

  /** As últimas linhas do que aconteceu, para copiar quando algo dá errado. */
  String detalhes() {
    StringBuilder texto = new StringBuilder();
    synchronized (registro) {
      for (String linha : registro) texto.append(linha).append('\n');
    }
    return texto.toString();
  }

  boolean vivo() {
    try {
      processo.exitValue();
      return false;
    } catch (IllegalThreadStateException e) {
      return true;
    }
  }

  boolean parando() {
    return parando;
  }

  /** O celular mudou de rede: a ponte refaz os caminhos. */
  void avisarRede() {
    if (parando) return;
    try {
      OutputStream entrada = processo.getOutputStream();
      entrada.write("rede\n".getBytes("UTF-8"));
      entrada.flush();
    } catch (IOException e) {  // já saiu
      registrar("aviso de rede não chegou");
    }
  }

  /** Manda parar e volta na hora; se o processo não sair sozinho, é morto. */
  void parar() {
    if (parando) return;
    fecharEntrada();
    new Thread(new Runnable() {
      @Override
      public void run() {
        terminar();
      }
    }).start();
  }

  /** Para e só volta depois que o processo saiu (as chaves não podem ter dois donos). */
  void pararEEsperar() {
    fecharEntrada();
    terminar();
  }

  private void fecharEntrada() {
    parando = true;
    try {
      processo.getOutputStream().close();  // é o sinal para a ponte sair
    } catch (IOException e) {
      registrar("entrada já fechada");
    }
  }

  private void terminar() {
    if (!esperarSair(3000)) {
      processo.destroy();
      esperarSair(1000);
    }
  }

  private boolean esperarSair(long ms) {
    long fim = System.currentTimeMillis() + ms;
    while (vivo()) {
      if (System.currentTimeMillis() > fim) return false;
      try {
        Thread.sleep(50);
      } catch (InterruptedException e) {
        Thread.currentThread().interrupt();
        return false;
      }
    }
    return true;
  }

  private void esperarLeitura() {
    try {
      leitor.join(500);
    } catch (InterruptedException e) {
      Thread.currentThread().interrupt();
    }
  }
}
