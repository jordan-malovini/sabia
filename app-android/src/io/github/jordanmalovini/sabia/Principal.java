package io.github.jordanmalovini.sabia;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.ConnectivityManager;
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
import android.webkit.WebResourceResponse;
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
 * O app do Sabiá: acha o controlador (no Wi-Fi de casa ou pelo Tailscale que vai
 * dentro do app), mostra a página dele e, na saída, desliga o Tailscale.
 * Todas as funções continuam na página, então o app quase nunca precisa mudar.
 */
public class Principal extends Activity {
  private static final int PEDIDO_ARQUIVO = 1;
  private static final int PEDIDO_SALVAR = 2;
  private static final String SEM_REDE = "O celular está sem internet. Ligue o Wi-Fi ou os dados móveis.";
  private static final long ESPERA_TAILSCALE_MS = 45000;

  private static final int FUNDO = 0xFFF6F4EE;
  private static final int TEXTO = 0xFF1B2A22;
  private static final int SUAVE = 0xFF55635B;
  private static final int VERDE = 0xFF2F6B4F;

  private enum Tela { AJUSTE, CONECTANDO, ENTRAR, ERRO, PAGINA }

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
  private boolean teste;             // "Sabiá teste": vai sempre pelo Tailscale do app

  @Override
  protected void onCreate(Bundle salvo) {
    super.onCreate(salvo);
    ajustes = getSharedPreferences("sabia", MODE_PRIVATE);
    teste = getPackageName().endsWith(".teste");
    Desligador.religar = false;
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
    final String casa = enderecoDeCasa();
    final String tailscale = ajustes.getString("tailscale", "");
    mostrarEspera("Procurando o Sabiá…");
    new Thread(new Runnable() {
      @Override
      public void run() {
        if (!casa.isEmpty()) {  // no Wi-Fi de casa nem precisa do Tailscale
          Sabia.Resposta r = Sabia.sondar(casa, null, 1500, 3000);
          if (r != null) {
            achou(minha, casa, r);
            return;
          }
        }
        if (tailscale.isEmpty()) {
          falhou(minha, teste
              ? "O Sabiá teste usa só o Tailscale: falta o endereço 100.x.y.z."
              : "Não achei o Sabiá em " + casa + ".\nO celular está no Wi-Fi de casa?");
          return;
        }
        peloTailscale(minha, tailscale);
      }
    }).start();
  }

  /** O endereço da rede de casa que vale tentar, ou "". */
  private String enderecoDeCasa() {
    return teste ? "" : ajustes.getString("casa", "");
  }

  /** Liga o Tailscale do app, pede a entrada na conta se faltar e espera o controlador. */
  private void peloTailscale(int minha, String destino) {
    if (!temRede()) {
      falhou(minha, SEM_REDE);
      return;
    }
    Tunel tunel;
    try {
      tunel = TunelDoApp.ligar(getApplicationContext(), destino, teste ? "sabia-app-teste" : "sabia-app");
    } catch (IOException e) {
      falhou(minha, "O Tailscale do app não abriu neste celular.\n" + e.getMessage());
      return;
    }
    situar(minha, "Conectando pelo Tailscale…");
    long limite = SystemClock.elapsedRealtime() + ESPERA_TAILSCALE_MS;
    String mostrado = null;  // o que a tela de espera por você está mostrando
    while (minha == tentativa) {
      if (!tunel.vivo()) {
        String erro = tunel.erro();
        if (erro != null && erro.contains("netlinkrib")) falhou(minha, SEM_REDE);  // é como o Go diz isso
        else falhou(minha, "O Tailscale do app parou." + (erro == null ? "" : "\n" + erro));
        return;
      }
      String estado = tunel.estado();
      String entrar = tunel.entrar();
      boolean faltaEntrar = estado.equals("NeedsLogin") && entrar != null;
      boolean faltaAprovar = estado.equals("NeedsMachineAuth");
      if (faltaEntrar || faltaAprovar) {  // depende de você: sem prazo
        String agora = faltaEntrar ? entrar : "";
        if (!agora.equals(mostrado)) pedirEntrada(minha, faltaEntrar ? entrar : null);
        mostrado = agora;
        limite = SystemClock.elapsedRealtime() + ESPERA_TAILSCALE_MS;
      } else if (estado.equals("Running") && tunel.porta() > 0) {
        if (mostrado != null) esperarDeNovo(minha);
        mostrado = null;
        String endereco = "127.0.0.1:" + tunel.porta();
        Sabia.Resposta r = Sabia.sondar(endereco, TunelDoApp.cookie(), 5000, 10000);
        if (r != null) {
          achou(minha, endereco, r);
          return;
        }
      }
      if (SystemClock.elapsedRealtime() > limite) {
        falhou(minha, "O Sabiá não respondeu.\n\nConfira se o celular tem internet, se o controlador "
            + "está com energia e se o endereço está certo.\n\nSe você instalou o app várias vezes, apague "
            + "os aparelhos antigos no painel do Tailscale.");
        return;
      }
      SystemClock.sleep(500);
    }
  }

  /** O celular está em alguma rede (Wi-Fi ou dados)? */
  private boolean temRede() {
    return ((ConnectivityManager) getSystemService(CONNECTIVITY_SERVICE)).getActiveNetwork() != null;
  }

  private void situar(final int minha, final String frase) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha == tentativa && tela == Tela.CONECTANDO) situacao.setText(frase);
      }
    });
  }

  private void esperarDeNovo(final int minha) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha == tentativa) mostrarEspera("Conectando pelo Tailscale…");
      }
    });
  }

  private void pedirEntrada(final int minha, final String endereco) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha == tentativa) mostrarEntrada(endereco);
      }
    });
  }

  private void achou(final int minha, final String endereco, final Sabia.Resposta r) {
    runOnUiThread(new Runnable() {
      @Override
      public void run() {
        if (minha != tentativa) return;
        guardarEnderecoDeCasa(r.ipDeCasa);
        if (ehDoTunel(endereco)) {  // a página precisa da chave para passar pela ponte
          CookieManager.getInstance().setCookie(Sabia.url(endereco), TunelDoApp.cookie() + "; Path=/; HttpOnly");
        }
        abrirPagina(endereco);
      }
    });
  }

  /** Aprende o IP de casa para, da próxima vez, entrar direto sem o Tailscale. */
  private void guardarEnderecoDeCasa(String ip) {
    if (teste || ip == null || !ajustes.getBoolean("casaAutomatica", true)) return;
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
  private static boolean ehDoTunel(String endereco) {
    return endereco.startsWith("127.0.0.1:");
  }

  private static String chaveDe(String endereco) {
    return ehDoTunel(endereco) ? TunelDoApp.cookie() : null;
  }

  private void conferirPagina() {
    final int minha = tentativa;
    final String endereco = aberto;
    new Thread(new Runnable() {
      @Override
      public void run() {
        boolean ponteCaiu = ehDoTunel(endereco) && TunelDoApp.ligada() == null;
        if (!ponteCaiu) {
          if (Sabia.sondar(endereco, chaveDe(endereco), 4000, 6000) != null) return;
          SystemClock.sleep(1500);
          if (Sabia.sondar(endereco, chaveDe(endereco), 4000, 6000) != null) return;
        }
        runOnUiThread(new Runnable() {
          @Override
          public void run() {
            if (minha == tentativa && tela == Tela.PAGINA) conectar();
          }
        });
      }
    }).start();
  }

  /** Na tela de erro, ao voltar ao app: tenta de novo sem trocar de tela. */
  private void conferirCaladinho() {
    final int minha = tentativa;
    final String casa = enderecoDeCasa();
    Tunel tunel = TunelDoApp.ligada();
    if (tunel == null && !ajustes.getString("tailscale", "").isEmpty()) {
      conectar();  // o Tailscale do app tinha parado (sem internet, por exemplo)
      return;
    }
    final String ponte = tunel != null && tunel.porta() > 0 ? "127.0.0.1:" + tunel.porta() : "";
    new Thread(new Runnable() {
      @Override
      public void run() {
        for (String endereco : new String[] {casa, ponte}) {
          if (endereco.isEmpty()) continue;
          Sabia.Resposta r = Sabia.sondar(endereco, chaveDe(endereco), 4000, 6000);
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
  // Telas do app (fora a página: endereço, esperando, entrar na conta e erro)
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
    TextView nome = texto(teste ? "Sabiá teste" : "Sabiá", 30, VERDE);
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
    final String detalhes = TunelDoApp.detalhes();
    if (!detalhes.isEmpty()) {
      painel.addView(botao("Copiar detalhes", false, new View.OnClickListener() {
        @Override
        public void onClick(View v) {
          ClipboardManager copia = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
          copia.setPrimaryClip(ClipData.newPlainText("Sabiá", detalhes));
          aviso("Copiado. Cole na conversa para ver o que houve.");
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

  /** Falta você: entrar na conta (com o endereço) ou aprovar o aparelho no painel (sem). */
  private void mostrarEntrada(final String endereco) {
    limparPainel(Tela.ENTRAR);
    painel.addView(texto(endereco != null
        ? "Falta entrar na sua conta do Tailscale. É só desta vez."
        : "Falta aprovar este aparelho no painel do Tailscale.", 16, TEXTO), linha(8));
    painel.addView(botao(endereco != null ? "Entrar" : "Abrir o painel", true, new View.OnClickListener() {
      @Override
      public void onClick(View v) {
        String onde = endereco != null ? endereco : "https://login.tailscale.com/admin/machines";
        saidaEsperada = true;  // vai ao navegador e volta: não desligar agora
        abrirFora(new Intent(Intent.ACTION_VIEW, Uri.parse(onde)));
      }
    }), linha(24));
    painel.addView(texto("Use a mesma conta de sempre, confirme e volte para o app.", 13, SUAVE), linha(8));
    painel.addView(botao("Mudar o endereço", false, new View.OnClickListener() {
      @Override
      public void onClick(View v) {
        mostrarAjuste();
      }
    }), linha(24));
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
        if (pedido.isForMainFrame()) paginaFalhou("A página não abriu: " + erro.getDescription());
      }

      @Override
      public void onReceivedHttpError(WebView v, WebResourceRequest pedido, WebResourceResponse resposta) {
        // A ponte (ou a porta remota) responde 502 quando não alcança o controlador.
        if (pedido.isForMainFrame() && resposta.getStatusCode() >= 500) {
          paginaFalhou("A página não abriu: o Sabiá não respondeu.");
        }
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

  private void paginaFalhou(String motivo) {
    if (tela != Tela.PAGINA) return;
    aberto = null;  // na próxima vez, carrega de novo
    tentativa++;
    mostrarErro(motivo);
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
    TunelDoApp.mudouARede();  // enquanto estava fora, pode ter trocado de rede
    if (Desligador.religar) {
      Desligador.religar = false;
      if (tela != Tela.AJUSTE) conectar();
    }
  }

  @Override
  protected void onDestroy() {
    tentativa++;  // larga as esperas em andamento
    super.onDestroy();
  }

  @Override
  protected void onStop() {
    avisarDesligador(saidaEsperada ? Desligador.VOLTA_JA : Desligador.SAIU);
    super.onStop();
  }

  private void avisarDesligador(String acao) {
    try {
      startService(new Intent(this, Desligador.class).setAction(acao));
    } catch (IllegalStateException e) {  // o Android não deixou esperar: desliga já
      if (Desligador.SAIU.equals(acao)) Desligador.desligar();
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
      conferirPagina();  // o Tailscale pode ter caído enquanto estava aqui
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
    Desligador.desligar();
    super.onBackPressed();
  }
}
