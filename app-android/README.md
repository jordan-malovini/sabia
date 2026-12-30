# App Android do Sabiá

Um toque no ícone e a página do controlador abre, em casa ou longe:

1. Se o celular alcança o controlador pelo Wi-Fi de casa, abre direto.
2. Se não, abre pelo Tailscale **que vai dentro do próprio app**: não precisa do app do Tailscale nem de VPN.

Ao sair do app, o Tailscale dele desliga: na hora ao arrastar para fora dos recentes ou voltar até sair, e uns
30 segundos depois de ir para a tela inicial ou outro app. Os outros apps do celular nunca passam por ele.

Tudo o que se faz continua sendo a página do Sabiá. Por isso o app quase nunca precisa mudar.

## Instalar

1. No celular, baixe o [`sabia.apk`](https://github.com/jordan-malovini/sabia/releases/download/app/sabia.apk) e toque nele.
   O Android pede para permitir a instalação de apps desconhecidos; o Play Protect pode pedir para verificar o app.
2. Na primeira vez, digite o endereço do Tailscale do controlador (`100.x.y.z`).
   O de casa o app aprende sozinho na primeira conexão.
3. Se aparecer **Entrar**, toque, entre na sua conta do Tailscale, confirme e volte para o app. É uma vez só.
4. Digite a senha da página (o app é um endereço novo para ela, então ela pede de novo uma vez).

No [painel do Tailscale](https://login.tailscale.com/admin/machines), o celular aparece como `sabia-app`:

- em **⋯ > Disable key expiry**, para ele não pedir para entrar de novo daqui a alguns meses;
- **apague os `sabia-app` antigos** (de instalações anteriores): a porta remota guarda só alguns aparelhos.

Para trocar o endereço depois: **Ajustes > Sistema > Trocar o endereço no app** (ou, se não conectar, o botão na tela de erro).

## Se não conectar

- A tela de erro tem **Copiar detalhes**: cole na conversa para ver o que houve.
- Confira se o controlador e a porta remota estão com energia e se a internet de casa está de pé.
- Se o celular recusar a instalação por cima, desinstale a versão antiga antes. Os ajustes e a entrada no
  Tailscale se perdem.

## Sabiá teste

`TESTE=1 ./construir.sh` monta um segundo app, "Sabiá teste", que se instala ao lado do normal e vai sempre pelo
Tailscale de dentro (não tenta o Wi-Fi de casa). Serve para experimentar sem mexer no que já funciona.

## Como é por dentro

- `ponte/`: um programa em Go com o Tailscale ([tsnet](https://pkg.go.dev/tailscale.com/tsnet)). Ele entra na rede
  como um aparelho próprio e repassa `http://127.0.0.1:47821` para o controlador.
- O app o liga quando precisa e o desliga na saída (`TunelDoApp`, `Desligador`).
- Só o app passa pela ponte: cada pedido leva um cookie com uma chave sorteada quando o app abre.
- A ponte só liga para aparelhos da sua própria rede Tailscale, e não manda registros para a Tailscale.

## Montar no computador

No Ubuntu 24.04:

    sudo apt-get install default-jdk-headless aapt apksigner zipalign dalvik-exchange android-sdk-platform-23 zip
    app-android/testar.sh
    app-android/construir.sh   # gera app-android/build/sabia.apk

Precisa também do Go (a versão do `ponte/go.mod`) e, para celulares de 32 bits, do NDK do Android
(`ANDROID_NDK_HOME`). Os testes da ponte: `cd app-android/ponte && go test ./...`.

O GitHub faz o mesmo a cada mudança (`.github/workflows/app.yml`) e publica na versão `app`.

Sem uma chave própria (variáveis `CHAVE` e `SENHA`), cada montagem usa uma chave nova: para instalar
por cima de uma versão antiga, desinstale-a antes. Nenhuma chave fica no repositório.

Desinstalar apaga também a entrada no Tailscale, e cada entrada nova é mais um aparelho na sua conta. A porta
remota (ESP32-C3) guarda só 8. Para a versão `app` instalar sempre por cima, guarde uma chave nos segredos do
repositório (**Settings > Secrets and variables > Actions**): `APP_CHAVE` (o arquivo `.jks` em base64) e `APP_SENHA`.

Em 2027 o Google começa a exigir cadastro do desenvolvedor para instalar apps. Para quem não tiver,
o Android oferece um "fluxo avançado" (liberar apps não verificados, com um dia de espera) e a instalação
pelo computador com `adb install`
([perguntas do Google](https://developer.android.com/developer-verification/guides/faq)).
