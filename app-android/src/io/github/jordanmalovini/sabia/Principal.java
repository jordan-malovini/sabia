package io.github.jordanmalovini.sabia;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.DownloadListener;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.io.OutputStream;

/**
 * O app do Sabiá: acha o controlador (no Wi-Fi de casa ou ligando o Tailscale),
 * mostra a página dele e, na saída, desliga o Tailscale que tiver ligado.
 * Todas as funções continuam na página, então o app quase nunca precisa mudar.
 */
public class Principal extends Activity {
  static final String TAILSCALE = "com.tailscale.ipn";
  private static final String CONECTAR_TAILSCALE = "com.tailscale.ipn.CONNECT_VPN";
  private static final int PEDIDO_ARQUIVO = 1;
  private static final int PEDIDO_SALVAR = 2;
  private static final long ESPERA_TAILSCALE_MS = 45000;

  private static final int FUNDO = 0xFFF6F4EE;
  private static final int TEXTO = 0xFF1B2A22;
  private static final int SUAVE = 0xFF55635B;
  private static final int VERDE = 0xFF2F6B4F;

  private enum Tela { AJUSTE, CONECTANDO, ERRO, PAGINA }

  private SharedPreferences ajustes;
  private WebView pagina;
  private ScrollView moldura;
  private LinearLayout painel;
  private TextView situacao;
  private Tela tela = Tela.CONECTANDO;
  private volatile int tentativa;    // cada nova conexão invalida as anteriores
  private String aberto;             // endereço carregado na página
  private ValueCallback<Uri[]> retornoArquivo;
  private byte[] paraSalvar;
  private boolean saidaEsperada;     // abrimos outra tela e a pessoa vai voltar

  @Override
  protected void onCreate(Bundle salvo) {
    super.onCreate(salvo);
    ajustes = getSharedPreferences("sabia", MODE_PRIVATE);
    Desligador.religar = false;
    if (!temVpn()) ajustes.edit().putBoolean(Desligador.LIGUEI, false).apply();  // anotação velha
    montar();
    if (ajustes.getString("tailscale", "").isEmpty() && ajustes.getString("casa", "").isEmpty()) {
      mostrarAjuste();
    } else {
      conectar();
    }
  }

  // ---------------------------------------------------------------------
  // Conexão
  // ---------------------------------------------------------------------

  private void conectar() {
    final int minha = ++tentativa;
    final String casa = ajustes.getString("casa", "");
    final String tailscale = ajustes.getString("tailscale", "");
    mostrarEspera("Procurando o Sabiá…");
    new Thread(new Runnable() {
      @Override
      public void run() {
        if (!casa.isEmpty()) {  // no Wi-Fi de casa nem precisa do Tailscale
          Sabia.Resposta r = Sabia.sondar(casa, 1500, 3000);
          if (r != null) {
            achou(minha, casa, r);
            return;
          }
        }
        if (tailscale.isEmpty()) {
          falhou(minha, "Não achei o Sabiá em " + casa + ".\nO celular está no Wi-Fi de casa?");
          return;
        }
        if (!temTailscale()) {
          falhou(minha, "Fora de casa o app usa o Tailscale, e ele não está instalado neste celular.");
          return;
        }
        ligarTailscale(minha);
        long fim = SystemClock.elapsedRealtime() + ESPERA_TAILSCALE_MS;
        do {
          Sabia.Resposta r = Sabia.sondar(tailscale, 5000, 8000);
          if (r != null) {
            achou(minha, tailscale, r);
            return;
          }
          SystemClock.sleep(1000);
        } while (minha == tentativa && SystemClock.elapsedRealtime() < fim);
        falhou(minha, "O Sabiá não respondeu.\n\nConfira se o Tailscale está ligado (abra o app dele uma vez), "
            + "se o celular tem internet e se o controlador está com energia.");
      }
    }).start();
  }

  private boolean temTailscale() {
    try {
      getPackageManager().getPackageInfo(TAILSCALE, 0);
      return true;
    } catch (PackageManager.NameNotFoundException e) {
      return false;
    }
  }

  /** Manda o app do Tailscale ligar a VPN. Se faltar login ou permissão, ele mesmo abre e pede. */
  private void ligarTailscale(final int minha) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha != tentativa) return;
        situacao.setText("Ligando o Tailscale…");
        // Anota se quem está ligando é o app: só nesse caso ele desliga depois.
        boolean acabamosDeDesligar = Desligador.desligadoEm > 0
            && SystemClock.elapsedRealtime() - Desligador.desligadoEm < 10000;
        if (acabamosDeDesligar || !temVpn()) ajustes.edit().putBoolean(Desligador.LIGUEI, true).apply();
        try {
          startActivity(new Intent(CONECTAR_TAILSCALE).setPackage(TAILSCALE));
        } catch (ActivityNotFoundException e) {  // Tailscale antigo: só aceita o aviso em segundo plano
          sendBroadcast(new Intent(CONECTAR_TAILSCALE).setClassName(TAILSCALE, TAILSCALE + ".IPNReceiver"));
        } catch (SecurityException e) {
          aviso("Não consegui ligar o Tailscale. Abra o app dele.");
        }
      }
    });
  }

  private boolean temVpn() {
    ConnectivityManager redes = (ConnectivityManager) getSystemService(CONNECTIVITY_SERVICE);
    for (Network rede : redes.getAllNetworks()) {
      NetworkCapabilities c = redes.getNetworkCapabilities(rede);
      if (c != null && c.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return true;
    }
    return false;
  }

  private void achou(final int minha, final String endereco, final Sabia.Resposta r) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha != tentativa) return;
        guardarEnderecoDeCasa(r.ipDeCasa);
        abrirPagina(endereco);
      }
    });
  }

  /** Aprende o IP de casa para, da próxima vez, entrar direto sem o Tailscale. */
  private void guardarEnderecoDeCasa(String ip) {
    if (ip == null || !ajustes.getBoolean("casaAutomatica", true)) return;
    ajustes.edit().putString("casa", ip).apply();
  }

  private void falhou(final int minha, final String motivo) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha == tentativa) mostrarErro(motivo);
      }
    });
  }

  /** Voltando ao app: se o caminho até o controlador caiu, conecta de novo. */
  private void conferirPagina() {
    final int minha = tentativa;
    final String endereco = aberto;
    new Thread(new Runnable() {
      @Override
      public void run() {
        if (Sabia.sondar(endereco, 4000, 6000) != null) return;
        SystemClock.sleep(1500);
        if (Sabia.sondar(endereco, 4000, 6000) != null) return;
        runOnUiThread(new Runnable() {
          @Override
          public void run() {
            if (minha == tentativa && tela == Tela.PAGINA) conectar();
          }
        });
      }
    }).start();
  }

  /** Na tela de erro, ao voltar (do Tailscale, por exemplo): tenta sem abrir nada. */
  private void conferirCaladinho() {
    final int minha = tentativa;
    final String casa = ajustes.getString("casa", "");
    final String tailscale = ajustes.getString("tailscale", "");
    new Thread(new Runnable() {
      @Override
      public void run() {
        for (String endereco : new String[] {casa, tailscale}) {
          if (endereco.isEmpty()) continue;
          Sabia.Resposta r = Sabia.sondar(endereco, 4000, 6000);
          if (r != null) {
            achou(minha, endereco, r);
            return;
          }
        }
      }
    }).start();
  }

  private void abrirPagina(String endereco) {
    boolean mesma = endereco.equals(aberto);
    aberto = endereco;
    tela = Tela.PAGINA;
    moldura.setVisibility(View.GONE);
    pagina.setVisibility(View.VISIBLE);
    if (!mesma) pagina.loadUrl(Sabia.url(endereco));
  }

  // ---------------------------------------------------------------------
  // Telas do app (fora a página, são três: endereço, esperando e erro)
  // ---------------------------------------------------------------------

  private void montar() {
    FrameLayout raiz = new FrameLayout(this);
    raiz.setBackgroundColor(FUNDO);

    pagina = new WebView(this);
    prepararPagina();
    raiz.addView(pagina, new FrameLayout.LayoutParams(-1, -1));

    moldura = new ScrollView(this);
    moldura.setFillViewport(true);
    painel = new LinearLayout(this);
    painel.setOrientation(LinearLayout.VERTICAL);
    painel.setGravity(Gravity.CENTER);
    painel.setPadding(dp(28), dp(28), dp(28), dp(28));
    moldura.addView(painel, new ViewGroup.LayoutParams(-1, -1));
    raiz.addView(moldura, new FrameLayout.LayoutParams(-1, -1));

    setContentView(raiz);
  }

  private void limparPainel(Tela nova) {
    tela = nova;
    painel.removeAllViews();
    pagina.setVisibility(View.INVISIBLE);
    moldura.setVisibility(View.VISIBLE);
    TextView nome = texto("Sabiá", 30, VERDE);
    nome.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
    painel.addView(nome, linha(0));
  }

  private void mostrarEspera(String frase) {
    limparPainel(Tela.CONECTANDO);
    painel.addView(new ProgressBar(this), new LinearLayout.LayoutParams(dp(48), dp(48)));
    situacao = texto(frase, 16, SUAVE);
    painel.addView(situacao, linha(16));
  }

  private void mostrarErro(String motivo) {
    limparPainel(Tela.ERRO);
    painel.addView(texto(motivo, 16, TEXTO), linha(8));
    painel.addView(botao("Tentar de novo", true, new View.OnClickListener() {
      @Override
      public void onClick(View v) {
        conectar();
      }
    }), linha(24));
    if (!ajustes.getString("tailscale", "").isEmpty()) {
      final boolean instalado = temTailscale();
      painel.addView(botao(instalado ? "Abrir o Tailscale" : "Instalar o Tailscale", false, new View.OnClickListener() {
        @Override
        public void onClick(View v) {
          abrirTailscale(instalado);
        }
      }), linha(8));
    }
    painel.addView(botao("Mudar o endereço", false, new View.OnClickListener() {
      @Override
      public void onClick(View v) {
        mostrarAjuste();
      }
    }), linha(8));
  }

  private void mostrarAjuste() {
    tentativa++;  // desiste de qualquer conexão em andamento
    limparPainel(Tela.AJUSTE);
    painel.addView(texto("Endereço do Sabiá no Tailscale", 16, TEXTO), linha(8));
    final EditText tailscale = campo("100.x.y.z", ajustes.getString("tailscale", ""));
    painel.addView(tailscale, linha(4));
    painel.addView(texto("É o que você abre hoje no navegador quando está fora.", 13, SUAVE), linha(4));

    painel.addView(texto("Endereço no Wi-Fi de casa (opcional)", 16, TEXTO), linha(20));
    final boolean automatico = ajustes.getBoolean("casaAutomatica", true);
    final EditText casa = campo("deixe vazio", automatico ? "" : ajustes.getString("casa", ""));
    painel.addView(casa, linha(4));
    painel.addView(texto("Vazio, o app descobre sozinho na primeira conexão.", 13, SUAVE), linha(4));

    painel.addView(botao("Salvar e conectar", true, new View.OnClickListener() {
      @Override
      public void onClick(View v) {
        String t = Sabia.normalizar(tailscale.getText().toString());
        String c = Sabia.normalizar(casa.getText().toString());
        boolean ruim = (t.isEmpty() && tailscale.getText().toString().trim().length() > 0)
            || (c.isEmpty() && casa.getText().toString().trim().length() > 0);
        if (ruim || (t.isEmpty() && c.isEmpty())) {
          aviso("Confira o endereço. Exemplo: 100.90.12.34");
          return;
        }
        SharedPreferences.Editor e = ajustes.edit();
        // Mudou o endereço de fora: o de casa aprendido pode ser de outro controlador.
        if (c.isEmpty() && !t.equals(ajustes.getString("tailscale", ""))) e.remove("casa");
        if (c.isEmpty() && !automatico) e.remove("casa");
        if (!c.isEmpty()) e.putString("casa", c);
        e.putBoolean("casaAutomatica", c.isEmpty()).putString("tailscale", t).apply();
        aberto = null;
        conectar();
      }
    }), linha(24));
  }

  private void abrirTailscale(boolean instalado) {
    Intent i = instalado ? getPackageManager().getLaunchIntentForPackage(TAILSCALE) : null;
    if (i == null) i = new Intent(Intent.ACTION_VIEW, Uri.parse("https://play.google.com/store/apps/details?id=" + TAILSCALE));
    saidaEsperada = true;  // foi mexer no Tailscale: não desligar enquanto isso
    abrirFora(i);
  }

  private TextView texto(String conteudo, int tamanho, int cor) {
    TextView t = new TextView(this);
    t.setText(conteudo);
    t.setTextSize(TypedValue.COMPLEX_UNIT_SP, tamanho);
    t.setTextColor(cor);
    t.setGravity(Gravity.CENTER);
    return t;
  }

  private EditText campo(String dica, String valor) {
    EditText e = new EditText(this);
    e.setHint(dica);
    e.setText(valor);
    e.setSingleLine(true);
    e.setGravity(Gravity.CENTER);
    e.setTextColor(TEXTO);
    e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
    return e;
  }

  private Button botao(String rotulo, boolean principal, View.OnClickListener acao) {
    Button b = new Button(this);
    b.setText(rotulo);
    b.setAllCaps(false);
    b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
    GradientDrawable fundo = new GradientDrawable();
    fundo.setCornerRadius(dp(12));
    fundo.setColor(principal ? VERDE : 0xFFFFFFFF);
    fundo.setStroke(dp(1), principal ? VERDE : 0xFFDDD8C9);
    b.setBackground(fundo);
    b.setTextColor(principal ? 0xFFFFFFFF : TEXTO);
    b.setStateListAnimator(null);
    b.setMinHeight(dp(52));
    b.setOnClickListener(acao);
    return b;
  }

  private LinearLayout.LayoutParams linha(int acimaDp) {
    LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
    p.topMargin = dp(acimaDp);
    return p;
  }

  private int dp(int valor) {
    return Math.round(valor * getResources().getDisplayMetrics().density);
  }

  private void aviso(String frase) {
    Toast.makeText(this, frase, Toast.LENGTH_LONG).show();
  }

  private void abrirFora(Intent i) {
    try {
      startActivity(i);
    } catch (ActivityNotFoundException e) {
      aviso("Nenhum app abre isso.");
    }
  }

  // ---------------------------------------------------------------------
  // A página do controlador dentro do app
  // ---------------------------------------------------------------------

  private void prepararPagina() {
    WebSettings s = pagina.getSettings();
    s.setJavaScriptEnabled(true);
    s.setDomStorageEnabled(true);
    s.setAllowFileAccess(false);
    pagina.addJavascriptInterface(new Ponte(), "SabiaApp");

    pagina.setWebViewClient(new WebViewClient() {
      @Override
      public boolean shouldOverrideUrlLoading(WebView v, String url) {
        Uri u = Uri.parse(url);
        if (aberto != null && aberto.equals(u.getAuthority())) return false;
        abrirFora(new Intent(Intent.ACTION_VIEW, u));  // Drive, GitHub...: no navegador
        return true;
      }

      @Override
      public void onReceivedError(WebView v, WebResourceRequest pedido, WebResourceError erro) {
        if (!pedido.isForMainFrame() || tela != Tela.PAGINA) return;
        aberto = null;
        tentativa++;
        mostrarErro("A página não abriu: " + erro.getDescription());
      }
    });

    pagina.setWebChromeClient(new WebChromeClient() {  // também mostra os "confirmar?" da página
      @Override
      public boolean onShowFileChooser(WebView v, ValueCallback<Uri[]> retorno, FileChooserParams p) {
        if (retornoArquivo != null) retornoArquivo.onReceiveValue(null);
        retornoArquivo = retorno;
        Intent i = new Intent(Intent.ACTION_GET_CONTENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try {
          saidaEsperada = true;
          startActivityForResult(Intent.createChooser(i, "Escolher arquivo"), PEDIDO_ARQUIVO);
        } catch (ActivityNotFoundException e) {
          retornoArquivo = null;
          return false;
        }
        return true;
      }
    });

    pagina.setDownloadListener(new DownloadListener() {
      @Override
      public void onDownloadStart(String url, String agente, String disposicao, String tipo, long tamanho) {
        if (url.startsWith("http")) baixarEArquivar(url, Sabia.nomeDoArquivo(disposicao, "sabia.csv"), tipo);
        else aviso("Atualize o firmware do Sabiá para salvar este arquivo pelo app.");
      }
    });
  }

  private void baixarEArquivar(final String url, final String nome, final String tipo) {
    final String cookie = CookieManager.getInstance().getCookie(url);
    new Thread(new Runnable() {
      @Override
      public void run() {
        try {
          final byte[] dados = Sabia.baixar(url, cookie, 8000, 20000);
          runOnUiThread(new Runnable() {
            @Override
            public void run() {
              salvarComo(nome, tipo, dados);
            }
          });
        } catch (IOException e) {
          runOnUiThread(new Runnable() {
            @Override
            public void run() {
              aviso("Não consegui baixar o arquivo.");
            }
          });
        }
      }
    }).start();
  }

  /** Abre a tela do Android para escolher onde salvar. */
  private void salvarComo(String nome, String tipo, byte[] dados) {
    paraSalvar = dados;
    String mime = tipo == null || tipo.isEmpty() ? "application/octet-stream" : tipo.split(";")[0].trim();
    Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(mime);
    i.putExtra(Intent.EXTRA_TITLE, nome);
    try {
      saidaEsperada = true;
      startActivityForResult(i, PEDIDO_SALVAR);
    } catch (ActivityNotFoundException e) {
      aviso("Este celular não tem onde salvar arquivos.");
    }
  }

  /** O que a página pode pedir ao app (window.SabiaApp). */
  private final class Ponte {
    @JavascriptInterface
    public void salvarArquivo(final String nome, final String tipo, final String conteudo) {
      runOnUiThread(new Runnable() {
        @Override
        public void run() {
          try {
            salvarComo(Sabia.nomeDoArquivo("filename=\"" + nome + "\"", "sabia.txt"), tipo, conteudo.getBytes("UTF-8"));
          } catch (IOException e) {
            aviso("Não consegui salvar.");
          }
        }
      });
    }

    @JavascriptInterface
    public void mudarEndereco() {
      runOnUiThread(new Runnable() {
        @Override
        public void run() {
          mostrarAjuste();
        }
      });
    }
  }

  @Override
  protected void onActivityResult(int pedido, int resultado, Intent dados) {
    if (pedido == PEDIDO_ARQUIVO && retornoArquivo != null) {
      retornoArquivo.onReceiveValue(WebChromeClient.FileChooserParams.parseResult(resultado, dados));
      retornoArquivo = null;
    } else if (pedido == PEDIDO_SALVAR) {
      if (resultado == RESULT_OK && dados != null && dados.getData() != null && paraSalvar != null) {
        try {
          OutputStream saida = getContentResolver().openOutputStream(dados.getData());
          try {
            saida.write(paraSalvar);
          } finally {
            saida.close();
          }
          aviso("Arquivo salvo.");
        } catch (IOException e) {
          aviso("Não consegui salvar.");
        }
      }
      paraSalvar = null;
    }
  }

  // ---------------------------------------------------------------------
  // Vida do app
  // ---------------------------------------------------------------------

  @Override
  protected void onStart() {
    super.onStart();
    avisarDesligador(null);  // voltou: cancela o desligamento marcado
    if (Desligador.religar) {
      Desligador.religar = false;
      if (tela == Tela.PAGINA || tela == Tela.ERRO) conectar();
    }
  }

  @Override
  protected void onStop() {
    if (!saidaEsperada) avisarDesligador(Desligador.SAIU);
    super.onStop();
  }

  private void avisarDesligador(String acao) {
    try {
      startService(new Intent(this, Desligador.class).setAction(acao));
    } catch (IllegalStateException e) {  // o Android não deixou esperar: desliga já
      if (acao != null) Desligador.desligar(this);
    }
  }

  @Override
  protected void onResume() {
    super.onResume();
    saidaEsperada = false;
    pagina.onResume();
    if (tela == Tela.PAGINA) conferirPagina();
    else if (tela == Tela.ERRO) conferirCaladinho();
  }

  @Override
  protected void onPause() {
    CookieManager.getInstance().flush();  // mantém o "entrar" depois de fechar
    pagina.onPause();
    super.onPause();
  }

  @Override
  public void onBackPressed() {
    if (tela == Tela.AJUSTE && aberto != null) {  // veio da página: volta para ela
      tentativa++;
      abrirPagina(aberto);
      conferirPagina();  // o Tailscale pode ter desligado enquanto estava aqui
      return;
    }
    if (tela != Tela.PAGINA) {
      sair();
      return;
    }
    // "Voltar" fecha primeiro uma janelinha da página.
    pagina.evaluateJavascript("(function(){var d=document.querySelector('dialog[open]');if(d){d.close();return true}return false})()",
        new ValueCallback<String>() {
          @Override
          public void onReceiveValue(String fechou) {
            if ("true".equals(fechou)) return;
            if (pagina.canGoBack()) pagina.goBack();
            else sair();
          }
        });
  }

  private void sair() {  // "voltar" até fora do app: desliga sem esperar
    Desligador.desligar(this);
    super.onBackPressed();
  }
}
