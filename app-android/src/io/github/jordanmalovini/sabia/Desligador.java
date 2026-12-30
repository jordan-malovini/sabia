package io.github.jordanmalovini.sabia;

import android.app.Service;
import android.content.Intent;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

/**
 * Desliga o Tailscale do app quando a pessoa sai dele. É um serviço para o
 * Android não congelar a contagem enquanto o app está fora da tela, e para
 * saber quando o app é arrastado para fora dos recentes.
 */
public class Desligador extends Service {
  static final String SAIU = "saiu";
  static final String VOLTA_JA = "voltaJa";         // foi escolher arquivo ou entrar na conta
  private static final long ESPERA_MS = 30000;      // dá para olhar outro app e voltar
  private static final long ESPERA_LONGA_MS = 10 * 60000;

  static boolean religar;  // desligamos: ao voltar, conectar de novo

  private final Handler relogio = new Handler(Looper.getMainLooper());
  private final Runnable vencido = new Runnable() {
    @Override
    public void run() {
      desligar();
      stopSelf();
    }
  };

  static void desligar() {
    if (TunelDoApp.desligar()) religar = true;
  }

  @Override
  public int onStartCommand(Intent pedido, int bandeiras, int id) {
    relogio.removeCallbacks(vencido);  // voltou para o app: cancela
    String acao = pedido == null ? null : pedido.getAction();
    if (SAIU.equals(acao)) relogio.postDelayed(vencido, ESPERA_MS);
    else if (VOLTA_JA.equals(acao)) relogio.postDelayed(vencido, ESPERA_LONGA_MS);
    return START_NOT_STICKY;
  }

  @Override
  public void onTaskRemoved(Intent raiz) {  // arrastado para fora dos recentes: desliga já
    relogio.removeCallbacks(vencido);
    desligar();
    stopSelf();
  }

  @Override
  public IBinder onBind(Intent pedido) {
    return null;
  }
}
