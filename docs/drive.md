# Envio do registro ao Google Drive

O SABIÁ pode mandar o registro de cada dia para uma planilha no Google Drive. Quem recebe é um pequeno programa (Google Apps Script) que roda na sua conta do Google, de graça. O código dele está em [`tools/drive/Codigo.gs`](../tools/drive/Codigo.gs).

**Estado:** testado com uma conta de verdade em 03/12/2026, pelo botão "Enviar agora". O envio automático depois da meia-noite ainda está em observação.

## Como funciona

- Depois da meia-noite, o controlador envia o arquivo do dia que acabou (chuva, clima, regas e eventos).
- O script grava as linhas numa planilha por semana (`SABIA 2026-S46`, por exemplo), dentro da pasta `SABIA` do seu Drive.
- O controlador só considera o dia enviado quando o script responde que gravou. Enquanto não responde, o arquivo fica no cartão e o envio é tentado de novo (por até 60 dias).
- Reenviar o mesmo dia não duplica linhas.
- Sem internet nada se perde: a irrigação não depende do envio, e os arquivos ficam esperando.

## Instalar o script (uma vez)

1. Entre em [script.google.com](https://script.google.com) com a conta que vai guardar os dados. O ideal é uma conta só para o projeto.
2. Clique em **Novo projeto** e dê o nome `SABIA`.
3. Apague o que estiver no editor e cole o conteúdo de `tools/drive/Codigo.gs`.
4. Clique em **Implantar → Nova implantação**. Em "Tipo", escolha **App da Web**.
5. Em "Executar como", deixe **Eu**. Em "Quem pode acessar", escolha **Qualquer pessoa**.
6. Clique em **Implantar** e autorize o acesso ao Drive e às planilhas quando o Google pedir.
7. Copie o **URL do app da Web** (termina em `/exec`).

Para conferir, abra esse endereço no navegador: deve aparecer `{"ok":true,"servico":"SABIA"}`.

## Ligar no controlador

Na página do SABIÁ, em **Ajustes → Registro**:

1. Cole o endereço em "Endereço do Apps Script".
2. Ligue "Enviar ao Google Drive".
3. Escolha de quantas em quantas horas o controlador confere se há dias a enviar (aceita fração: 0,1 h = 6 min).
4. Salve.
5. Para testar na hora, toque em **Enviar agora**: vai o registro de hoje até o momento.

O toque em "Tudo certo", no topo da página, mostra até que dia o registro já foi enviado, ou o motivo da última falha.

## Alertas por e-mail e Telegram

Pelo mesmo script, o SABIÁ manda um e-mail (e uma mensagem no Telegram, se ligado) quando:

- uma rega da agenda não acontece: a energia voltou tarde demais, a rega interrompida não foi retomada ou o setor caiu fora da janela de horário;
- o controlador fica sem dar sinal (falta de energia, internet fora ou defeito), e de novo quando ele volta. O sinal vai a cada 5 min e o script confere a cada 5 min: o aviso sai cerca de 10 a 15 min depois;
- uma rega fica pausada além do limite e é parada;
- o controlador reinicia por erro do programa, a bateria do relógio está fraca ou um firmware novo falha e o anterior volta.

Pulos de propósito (solo com água, chuva, previsão de chuva, pausa) não geram aviso.

### Ligar (uma vez)

A ordem importa: se a nova versão for publicada antes de autorizar o envio de e-mail, o script para de receber os registros.

Quem já tinha os alertas ligados faz os passos 1 a 3 de novo ao atualizar o script: é o passo 2 que troca a conferência para de 5 em 5 min.

1. No [script.google.com](https://script.google.com), abra o projeto `SABIA`, apague o código e cole o `tools/drive/Codigo.gs` novo. Salve.
2. No alto do editor, escolha a função `instalarAlertas` e clique em **Executar**. Autorize o que o Google pedir. Deve chegar o e-mail "SABIA: alertas instalados" (olhe também no spam).
3. Clique em **Implantar → Gerenciar implantações**, no lápis, em "Versão" escolha **Nova versão** e clique em **Implantar**. O endereço continua o mesmo.
4. Na página do SABIÁ, em **Ajustes → Registro e nuvem**, ligue "Alertas (e-mail e Telegram)" e salve.
5. Toque em **Mandar aviso de teste**.

Para mandar para outro e-mail, preencha `EMAIL_DESTINO` no começo do script (e publique uma nova versão). São no máximo 12 alertas por dia (os de "sem sinal" e "voltou" não entram na conta; o Google deixa mandar até 100 e-mails por dia numa conta comum).

### Telegram (opcional)

1. No Telegram, fale com o **@BotFather**, mande `/newbot` e siga as perguntas. Ele devolve um **token**. O token é uma senha: não mande para ninguém nem ponha no código.
2. Abra a conversa com o seu bot novo e toque em **Iniciar** (ou mande um "oi").
3. No editor do script, em **Configurações do projeto** (engrenagem) → **Propriedades do script**, adicione a propriedade `TELEGRAM_TOKEN` com o token e salve.
4. Volte ao editor, escolha a função `instalarTelegram` e clique em **Executar**. Se o Google pedir autorização, marque **todas** as caixas (uma delas é o acesso a um serviço externo). Deve chegar "SABIA: avisos no Telegram instalados." no Telegram.
5. Publique uma **nova versão** da implantação, como no passo 3 acima.

## Painel no computador

Para ver as planilhas em gráficos, use [`tools/painel`](../tools/painel/README.md).

## Cuidados

- **O endereço é a chave.** Quem tiver o endereço consegue gravar linhas na sua planilha (não consegue ler nada). Não publique o endereço. Se vazar, crie uma nova implantação e troque nos ajustes.
- O controlador não confere o certificado do Google ao enviar. Os dados não são sigilosos, mas é bom saber.
- Se mudar o código do script, é preciso criar uma **nova versão** da implantação para valer.

## Formato da planilha

| Coluna | Conteúdo |
| --- | --- |
| dia | data do registro |
| tipo | `chuva`, `clima`, `rega` ou `evento` |
| hora | hora do acontecimento |
| valor1 a valor5 | chuva: mm no intervalo de 10 min. Clima: máxima, mínima, umidade, pressão e luz da hora. Rega: setor e segundos. Evento: o texto. |
