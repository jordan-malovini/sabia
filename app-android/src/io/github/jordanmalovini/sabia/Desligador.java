package io.github.jordanmalovini.sabia;

import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;

/**
 * Desliga o Tailscale quando a pessoa sai do app, mas só se foi o app que ligou.
 * É um serviço para o Android não congelar a contagem enquanto o app está fora
 * da tela, e para saber quando o app é arrastado para fora dos recentes.
 */
public class Desligador extends Service {
  static final String SAIU = "saiu";
  static final String LIGUEI = "ligueiTailscale";  // ajuste: a VPN ligada é obra do app
  private static final long ESPERA_MS = 30000;     // dá para olhar outro app e voltar

  static boolean religar;   // desligamos: ao voltar, conectar de novo
  static long desligadoEm;  // quando, no relógio desde que o celular ligou

  private final Handler relogio = new Handler(Looper.getMainLooper());
  private final Runnable vencido = new Runnable() {
    @Override
    public void run() {
      desligar(Desligador.this);
      stopSelf();
    }
  };

  static void desligar(Context contexto) {
    SharedPreferences ajustes = contexto.getSharedPreferences("sabia", Context.MODE_PRIVATE);
    if (!ajustes.getBoolean(LIGUEI, false)) return;
    ajustes.edit().putBoolean(LIGUEI, false).apply();
    contexto.sendBroadcast(new Intent("com.tailscale.ipn.DISCONNECT_VPN")
        .setClassName(Principal.TAILSCALE, Principal.TAILSCALE + ".IPNReceiver"));
    religar = true;
    desligadoEm = SystemClock.elapsedRealtime();
  }

  @Override
  public int onStartCommand(Intent pedido, int bandeiras, int id) {
    relogio.removeCallbacks(vencido);  // voltou para o app: cancela
    if (pedido != null && SAIU.equals(pedido.getAction())) relogio.postDelayed(vencido, ESPERA_MS);
    return START_NOT_STICKY;
  }

  @Override
  public void onTaskRemoved(Intent raiz) {  // arrastado para fora dos recentes: desliga já
    relogio.removeCallbacks(vencido);
    desligar(this);
    stopSelf();
  }

  @Override
  public IBinder onBind(Intent pedido) {
    return null;
  }
}
