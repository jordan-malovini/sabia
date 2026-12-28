# App Android do Sabiá

Um toque no ícone e a página do controlador abre, em casa ou longe:

1. Se o celular alcança o controlador pelo Wi-Fi de casa, abre direto.
2. Se não, o app manda o Tailscale ligar (sem abrir a tela dele) e espera o controlador responder.

Ao sair, o app desliga o Tailscale, mas só se foi ele que ligou:

- arrastando o app para fora dos recentes, ou voltando até sair, desliga na hora;
- indo para a tela inicial ou outro app, desliga uns 30 segundos depois (voltando antes, nada muda).

Tudo o que se faz continua sendo a página do Sabiá. Por isso o app quase nunca precisa mudar.

## Instalar

1. Instale o [Tailscale](https://play.google.com/store/apps/details?id=com.tailscale.ipn) (ou atualize), entre na sua conta e ligue uma vez.
2. No celular, baixe o [`sabia.apk`](https://github.com/jordan-malovini/sabia/releases/download/app/sabia.apk) e toque nele.
   O Android pede para permitir a instalação de apps desconhecidos; o Play Protect pode pedir para verificar o app.
3. Na primeira vez, digite o endereço do Tailscale (`100.x.y.z`, o mesmo que você usa hoje no navegador).
   O de casa o app aprende sozinho na primeira conexão.

Para trocar o endereço depois: **Ajustes > Sistema > Trocar o endereço no app** (ou, se não conectar, o botão na tela de erro).

## Se não ligar o Tailscale sozinho

- Atualize o Tailscale: o comando que o app usa é recente.
- Na primeira vez, o Android pede permissão de VPN: abra o Tailscale e aceite.
- Alguns celulares matam apps em segundo plano: tire o Tailscale da economia de bateria.
- Sem app nenhum, outra opção é o Android deixar a VPN do Tailscale **sempre ligada**
  (Configurações > Rede > VPN > Tailscale) e criar um atalho da página na tela inicial.
  Nesse modo o Android não deixa a VPN desligar ao sair.

## Montar no computador

No Ubuntu 24.04:

    sudo apt-get install default-jdk-headless aapt apksigner zipalign dalvik-exchange android-sdk-platform-23 zip
    app-android/testar.sh
    app-android/construir.sh   # gera app-android/build/sabia.apk

O GitHub faz o mesmo a cada mudança (`.github/workflows/app.yml`) e publica na versão `app`.

Sem uma chave própria (variáveis `CHAVE` e `SENHA`), cada montagem usa uma chave nova: para instalar
por cima de uma versão antiga, desinstale-a antes. Nenhuma chave fica no repositório.

Em 2027 o Google começa a exigir cadastro do desenvolvedor para instalar apps. Para quem não tiver,
o Android oferece um "fluxo avançado" (liberar apps não verificados, com um dia de espera) e a instalação
pelo computador com `adb install`
([perguntas do Google](https://developer.android.com/developer-verification/guides/faq)).
