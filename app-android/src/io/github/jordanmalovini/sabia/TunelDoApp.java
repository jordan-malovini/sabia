package io.github.jordanmalovini.sabia;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.os.Handler;
import android.os.Looper;

import java.io.File;
import java.io.IOException;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * A ponte única do app, com o que só o Android sabe: onde o programa dela foi
 * instalado, onde guardar as chaves e quando o celular muda de rede.
 */
final class TunelDoApp {
  // Sempre a mesma porta: para a página, o endereço não muda e o login dela continua valendo.
  private static final int PORTA = 47821;
  // Sem isto, qualquer app do celular usaria a ponte. Muda a cada vez que o app abre.
  private static final String CHAVE = sortear();

  private static Tunel atual;
  private static String destinoAtual;
  private static boolean ouvindoRede;
  private static final Object LIGANDO = new Object();  // um "ligar" de cada vez
  private static final Handler RELOGIO = new Handler(Looper.getMainLooper());
  private static final Runnable AVISAR_DE_NOVO = new Runnable() {
    @Override
    public void run() {
      avisarRede();
    }
  };

  private TunelDoApp() {}

  /** O cookie que abre a ponte. */
  static String cookie() {
    return "sabia_app=" + CHAVE;
  }

  /** A ponte para o destino, ligando se for preciso. Não chamar na tela principal. */
  static Tunel ligar(Context contexto, String destino, String nome) throws IOException {
    synchronized (LIGANDO) {
      Tunel velho;
      synchronized (TunelDoApp.class) {
        if (atual != null && atual.vivo() && !atual.parando() && destino.equals(destinoAtual)) return atual;
        velho = atual;
      }
      // Espera fora da trava da classe: a tela principal não pode ficar parada por isso.
      if (velho != null) velho.pararEEsperar();

      List<String> comando = new ArrayList<String>();
      comando.add(new File(contexto.getApplicationInfo().nativeLibraryDir, "libsabiats.so").getPath());
      comando.add("-pasta");
      // Fora do backup do Android: a chave deste aparelho não pode ir parar em outro celular.
      comando.add(new File(contexto.getNoBackupFilesDir(), "tailscale").getPath());
      comando.add("-nome");
      comando.add(nome);
      comando.add("-destino");
      comando.add(destino);
      comando.add("-porta");
      comando.add(String.valueOf(PORTA));

      Map<String, String> ambiente = new HashMap<String, String>();
      ambiente.put("SABIA_CHAVE", CHAVE);
      ambiente.put("HOME", contexto.getNoBackupFilesDir().getPath());
      ambiente.put("TMPDIR", contexto.getCacheDir().getPath());

      synchronized (TunelDoApp.class) {
        ouvirRede(contexto);
        atual = new Tunel(comando, ambiente);
        destinoAtual = destino;
        return atual;
      }
    }
  }

  /** true se havia uma ponte ligada. */
  static synchronized boolean desligar() {
    if (atual == null || atual.parando() || !atual.vivo()) return false;
    atual.parar();
    return true;
  }

  /** A ponte que está ligada agora, ou null. */
  static synchronized Tunel ligada() {
    return atual != null && !atual.parando() && atual.vivo() ? atual : null;
  }

  static synchronized String detalhes() {
    return atual == null ? "" : atual.detalhes();
  }

  /** O celular pode ter mudado de rede. Avisa já e de novo daqui a pouco, quando ela estiver pronta. */
  static void mudouARede() {
    avisarRede();
    RELOGIO.removeCallbacks(AVISAR_DE_NOVO);
    RELOGIO.postDelayed(AVISAR_DE_NOVO, 3000);
  }

  private static synchronized void avisarRede() {
    if (atual != null && atual.vivo()) atual.avisarRede();
  }

  private static void ouvirRede(Context contexto) {
    if (ouvindoRede) return;
    ConnectivityManager redes = (ConnectivityManager) contexto.getApplicationContext()
        .getSystemService(Context.CONNECTIVITY_SERVICE);
    NetworkRequest comInternet = new NetworkRequest.Builder()
        .addCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).build();
    redes.registerNetworkCallback(comInternet, new ConnectivityManager.NetworkCallback() {
      @Override
      public void onAvailable(Network rede) {
        mudouARede();
      }

      @Override
      public void onLost(Network rede) {
        mudouARede();
      }
    });
    ouvindoRede = true;
  }

  private static String sortear() {
    byte[] bytes = new byte[16];
    new SecureRandom().nextBytes(bytes);
    StringBuilder texto = new StringBuilder();
    for (byte b : bytes) texto.append(String.format("%02x", b & 0xff));
    return texto.toString();
  }
}
