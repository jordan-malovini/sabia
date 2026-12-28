# Tutorial: do zero ao SABIÁ funcionando

Este guia é o caminho na ordem. Os detalhes de cada parte estão nos documentos linkados.

> **Segurança:** bomba e rede elétrica dão choque e podem queimar equipamento. Faça os primeiros testes com a **bomba desconectada**. A parte de 127/220 V deve ser feita por quem tem prática, com tudo desligado no disjuntor.

> **Estado do projeto:** em montagem na bancada. O acionamento dos 9 relés pelos conversores de nível ainda não foi validado por completo (só um sinal foi testado).

## 1. Separar as peças

A lista completa está em [hardware.md](hardware.md). Para os testes de bancada: ESP32-S3 N16R8, cabo USB **de dados**, RTC DS3231 com pilha, módulo BME280/BMP280, módulo microSD com cartão em FAT32, placa de relés, conversores de nível (3,3 V ↔ 5 V) para os 9 sinais e uma fonte. O display, o encoder, o sensor de luz e o pluviômetro podem entrar depois: o SABIÁ funciona sem eles.

## 2. Ligar os módulos

Siga as tabelas de [hardware.md](hardware.md#ligação-de-cada-módulo) e o [mapa de pinos](mapa-de-pinos.md).

- **Desligue o USB antes de mexer em qualquer fio.**
- Siga os **nomes impressos** em cada placa, não a posição dos pinos.
- Ligue um módulo de cada vez e confira antes de passar ao próximo.

**Relés, com conversor de nível:**

| No conversor | Vai em |
| --- | --- |
| LV | 3V3 |
| HV | 5V |
| GND (os dois lados) | GND comum do ESP, da fonte e da placa de relés |
| LV1, LV2... | GPIO do ESP: setores 1 a 8 em 4, 5, 6, 7, 15, 16, 17, 18 e bomba em 47 |
| HV1, HV2... (mesmo número do LV) | entrada do relé correspondente |

## 3. Gravar o programa

Na aba **Actions** do GitHub, abra a última execução verde de **Firmware** da versão que você quer, baixe o artefato `firmware-esp32s3-n16r8` e descompacte. Abra <https://espressif.github.io/esptool-js/> no Chrome ou no Edge.

| Situação | Arquivo | Endereço | O que acontece com os ajustes |
| --- | --- | --- | --- |
| Placa nova (primeira vez) | `sabia-n16r8-completo.bin` | `0x0` | não há ajustes ainda |
| **Atualizar** um SABIÁ já configurado | `firmware.bin` | `0x10000` | são mantidos |

- Ao atualizar, **não** use "Erase Flash" nem a imagem completa: ela apaga Wi-Fi, senha e endereço do Drive.
- Use a velocidade **115200**, na porta USB marcada **COM** (ou **UART**).
- Se não conectar: segure **BOOT**, aperte **RST**, solte o **BOOT** e clique em **Connect**.
- "The port is already open": feche as outras abas e programas que usam a porta e reconecte o cabo.
- No fim, aperte **RST**.
- Depois da primeira vez, atualize pela própria página: **Ajustes → Sistema → Atualizar o firmware**, com o `firmware.bin`. O firmware novo fica 5 minutos em teste (o "Tudo certo" mostra); se der erro nesse tempo, o anterior volta sozinho. Uma queda de energia nesses 5 minutos também faz voltar: é só gravar de novo.

## 4. Primeira configuração

1. No celular, entre na rede **SABIA** (senha `sabia1234`) e abra `http://192.168.4.1`.
2. Em **Ajustes → Rede**, preencha o Wi-Fi da casa e salve.
3. Volte o celular para o Wi-Fi da casa e abra `http://sabia.local`. Se não abrir, use o endereço IP que o comando `wifi` mostra no monitor serial.
4. Em **Ajustes → Segurança**, troque a senha da página. Troque também a senha da rede própria, em **Ajustes → Rede**.
5. Em **Ajustes → Data e hora**, deixe o acerto pela internet ligado e confira a hora.
6. Em **Ajustes → Setores**, dê nome aos setores e desative os que não existem.

## 5. Testar antes de ligar a bomba

1. Com a **bomba desconectada**, ligue um setor pela página, por 1 minuto.
2. Confira se atuou o relé certo e o da bomba, e se os dois desligam no fim.
3. Repita para os 8 setores.
4. Aperte **RST** e observe: nenhum relé deve atracar enquanto o ESP reinicia.

Se algo estiver errado, desligue tudo e não ligue a bomba até resolver.

## 6. Programar a rega

Em **Ajustes → Agenda**, há três programas (A, B e C). Em cada um: ligue o programa, escolha horários, dias e os minutos de cada setor, e salve. Setor com 0 minuto fica fora do programa.

O **ajuste pelo clima** vem desligado. Antes de ligar, informe a latitude em **Ajustes → Estação meteorológica** e meça a taxa de aplicação de cada setor ([como ele decide](decisoes/2026-11-13-balanco-hidrico-so-economiza.md)).

**Durante a rega** dá para mexer sem desligar a bomba:

- **Na tela:** gire o botão para pôr ou tirar minutos do setor que rega, e clique para confirmar. No menu, **Fila / ordem** passa um setor na frente, sobe, desce, muda o tempo ou tira da fila.
- **Na página:** botões de −5 a +5 min e, na fila, **Agora**, ▲, ▼ e ×.
- **No celular:** o [app Android](../app-android/README.md) abre a página com um toque.

## 7. Dados no Drive e painéis

1. Envio ao Drive: [drive.md](drive.md). Teste com **Enviar agora**.
2. Painel pelo link, no celular ou no PC: [tools/painel-drive](../tools/painel-drive/README.md).
3. Painel no computador a partir da planilha baixada: [tools/painel](../tools/painel/README.md).

## 8. O que o LED da placa está dizendo

| Luz | Significado | O que conferir |
| --- | --- | --- |
| piscada verde a cada 1 min | tudo certo | |
| verde contínuo | regando | |
| azul por 1 min | enviando ao Drive, sem falha | |
| azul e vermelho | o último envio falhou | linha "Google Drive" no estado do sistema (topo da página) |
| vermelho | relógio não encontrado | fios e pilha do RTC |
| amarelo | sem cartão SD ou falha ao gravar | cartão encaixado, FAT32, fios |
| roxo | sem sensor de clima | fios do BME280/BMP280 |
| branco | sem sensor de luz | esperado se o VEML7700 não estiver instalado |
| ciano | sem o Wi-Fi da casa | nome, senha e alcance do Wi-Fi |

Os avisos piscam. Com mais de um, cada um aparece por 10 s. Relés, display, pluviômetro e encoder não são conferidos pelo LED.

## 9. Problemas comuns

| Problema | O que fazer |
| --- | --- |
| Esqueci a senha da página | digite `senha padrao` no monitor serial (115200); volta para `sabia1234` |
| Sensores e cartão somem em alguns boots | veja no monitor serial a linha `boot:` e se há erro de PSRAM; confira se há fios nos GPIOs 0, 3, 45 ou 46 |
| Um módulo I2C não responde | digite `i2c` no monitor serial; confira 3V3, GND, SDA (21) e SCL (9) |
| Não aparece nada no painel do Drive | o envio automático só leva dias encerrados; use **Enviar agora** |
