# API da página web

A página (`firmware/data/index.html`) conversa com o ESP32 por JSON. Este documento é o contrato: o firmware implementa estes endereços, e a página já está escrita para usá-los.

O firmware implementa este contrato em `firmware/src/web.cpp` (servidor) e `firmware/lib/Api` (conversão do JSON, com testes). A página vai embutida no firmware: o `embutir_pagina.py` compacta o `index.html` a cada compilação, então uma gravação só leva tudo para a placa.

Se `/api/estado` não responder, a página entra em **modo demonstração** e simula tudo no navegador. É assim que ela funciona quando aberta direto do computador.

**Campos sem dado vêm `null`:** sem sensor de clima, sem relógio ou antes de o balanço hídrico ter um dia completo, a página mostra um traço ou um aviso no lugar.

## Sessão e segurança (RF16)

- Ler (`GET`) é livre. Quem está na rede vê o painel.
- Alterar (`POST`, `PUT`, `DELETE`) exige sessão. Sem ela, a resposta é **401** e a página pede a senha.
- A sessão é um cookie `HttpOnly` e `SameSite=Strict` criado pelo `POST /api/sessao`, que dura 1 ano. As sessões abertas ficam em até 4 vagas, e a vaga é liberada depois de `seguranca.sessaoMin` sem uso.
- O aparelho fica lembrado (até 6, guardando só o hash SHA-256 do token na NVS): o cookie reabre a sessão sem pedir a senha, mesmo depois de reiniciar. "Sair" esquece o aparelho; trocar a senha esquece todos.
- A senha da página fica gravada só como hash com sal. Depois de uma senha errada, o controlador recusa novas tentativas por 2 s (`429`).
- De fábrica a senha é `sabia1234` (ou a do `secrets.h`). Enquanto ela não for trocada, o estado traz `sessao.senhaPadrao: true` e a página avisa.

| Método | Caminho | Corpo | Resposta |
| --- | --- | --- | --- |
| `POST` | `/api/sessao` | `{"senha": "..."}` | `200 {"ok": true}` ou `401` |
| `DELETE` | `/api/sessao` | | `200 {"ok": true}` |

## Estado atual

`GET /api/estado`: a página chama a cada 3 s. Se passar de 30 s sem resposta, ela avisa e acinzenta os dados.

```json
{
  "versao": "0.4.0",
  "compilado": "Dec 19 2026 18:39:44",
  "hora": "2026-11-07T14:32:10-03:00",
  "sistema": {
    "wifi": true, "ip": "192.168.0.50", "modoAp": false,
    "cartaoSd": { "ok": true, "naFlash": false, "usoPct": 12 },
    "drive": { "ativo": true, "ultimoEnvio": "2026-11-06", "erro": null },
    "alertas": { "ativo": true, "sinalMin": 12, "erro": null },
    "rtc": true, "rtcSemBateria": false, "horaInternet": false, "sensorClima": "BMP280", "ligadoHa": 273600,
    "firmwareConfirmaS": null
  },
  // sensorClima: "BME280", "BMP280" (sem umidade) ou null sem sensor
  "sessao": { "logado": false, "senhaPadrao": false },
  "atual": {
    "setor": 4, "fase": "regando", "restanteS": 720, "duracaoS": 2400,
    "bomba": true, "origem": "programa A"
  },
  "fila": [ { "setor": 6, "duracaoS": 2400 } ],
  "proximaRega": { "programa": "B", "hora": "20:00", "quando": "hoje" },
  "pausaChuvaDias": 0,
  "retomada": null,
  "recuperacao": null,
  "adiandoPorChuva": false, "balancoAtivo": true, "avisoPluviometro": false,
  "clima": {
    "chuvaHojeMm": 4.2, "chuva24hMm": 4.2, "chuvaMesMm": 86, "tempC": 27.5,
    "tempMaxC": 31.2, "tempMinC": 21.4, "umidadePct": 62, "pressaoHpa": 1009.8, "lux": 54321,
    "et0HojeMm": 4.6, "et0Fonte": "internet"
  },
  "setores": [
    { "saldoPct": 62, "proxima": "20:00 · 35 min", "adiadoAte": null }
  ]
}
```

- `clima.ventoMs` e `clima.rajadaMs`: do anemômetro, se ligado, senão da previsão (`clima.ventoFonte`: `"anemometro"`, `"previsao"` ou `null`). `clima.chuvaPrevistaMm` só com a chuva prevista ligada.
- `vento`: `{ "ativo", "fase" ("livre", "esperando", "aguardando a queda prevista", "liberado"), "esperando" (parado só pela aspersão), "restanteMin", "limiteMs" }`.
- `sistema.previsao`: `{ "ativa", "idadeMin", "erro" }`; `sistema.anemometro`: ligado nos ajustes.
- `sistema.horaInternet`: o RTC não respondeu no boot e a hora vem da internet (plano B). Registro e agenda seguem; sem internet depois de uma queda de energia, fica sem hora até ela voltar.
- `sistema.firmwareConfirmaS`: firmware recém-atualizado, ainda em teste: segundos até ser confirmado. Se o ESP reiniciar antes, volta o anterior. `null` no firmware já confirmado.
- `sistema.rtcSemBateria`: o relógio (DS3231) parou numa queda de energia, então a bateria dele está fraca ou faltando. Some quando a hora é acertada (pela página ou pela internet).

- `hora` é a hora local do relógio (RTC), com o deslocamento do fuso escolhido (`-03:00` em Brasília); vem `null` se o relógio não responder.
- `atual` é `null` quando nada está regando. `origem` ainda não é enviado pelo firmware.
- `fase` segue o `Controlador`: `abrindo`, `regando`, `trocando`, `fechando` ou `pausa`. Em `trocando`, a válvula do próximo setor já abriu e a bomba continua ligada.
- Com a rega pausada (`fase` `pausado`), `atual.paraEmS` diz em quantos segundos ela para sozinha (`bomba.pausaMaxMin`). O tempo pausado não conta como água no registro.
- `origem` pode ser `programa A`, `programa B`, `programa C`, `ciclo`, `manual` ou `retomada`.
- `proximaRega` é o próximo início da agenda (`null` se nenhum programa estiver ligado). `quando` vem pronto para mostrar: `hoje`, `amanhã` ou o dia da semana.
- `pausaChuvaDias` é quantos dias faltam na pausa por chuva (0 = sem pausa).
- `retomada` deixa de ser `null` enquanto o controlador espera para retomar uma rega depois de uma queda de energia: `{ "faltamS": 540, "setor": 3, "setores": 2, "semEnergiaMin": 4 }`.
- `recuperacao` deixa de ser `null` quando um horário passou com a energia fora e a rega ainda vai começar: `{ "hora": "05:50", "faltaMin": 8 }` (`faltaMin` 0: esperando o que está regando terminar).
- `setores` tem sempre 8 itens. `saldoPct` é a água no solo em relação a `estacao.capacidadeSoloMm`. Sem `proxima`, a página calcula a próxima rega de cada setor pela agenda.
- `sistema.cartaoSd.naFlash` é `true` quando não há cartão e o registro vai para a memória interna do ESP. `ok` fica `false` se uma gravação falhar. `usoPct` só é medido na memória interna; com cartão vem `null`.
- `sistema.drive.ultimoEnvio` é o último dia confirmado pelo Drive; `erro` traz o motivo da última falha.
- `sistema.alertas`: alertas (e-mail e Telegram). `sinalMin` é há quantos minutos o script confirmou o último sinal de vida (`null` se nenhum desde que ligou ou salvou).
- `avisoPluviometro`: houve uma pausa por chuva e o pluviômetro não marcou nada nas últimas 24 h. Some quando ele marcar, com `dispensarAviso` ou ao cancelar a pausa.
- `adiandoPorChuva`: choveu mais que `chuvaAdiarMm` em 24 h e os inícios automáticos estão sendo pulados. `balancoAtivo`: o balanço hídrico está ajustando os tempos (ver `docs/decisoes/2026-11-13-balanco-hidrico-so-economiza.md`).
- `clima.et0HojeMm` é a evaporação do dia. `et0Fonte` diz de onde veio: `"internet"` (previsão do dia inteiro, Open-Meteo), `"sensor"` (estimativa com a máxima e a mínima até agora) ou `null`. `saldoPct` fica `null` até o balanço fechar um dia com temperatura e latitude. `adiadoAte` ainda não é enviado.

## Comandos

`POST /api/comando` (exige sessão)

| `acao` | Campos | O que faz |
| --- | --- | --- |
| `ligar` | `setor`, `minutos` | Põe o setor na fila (ou liga, se nada estiver regando). `minutos` é cortado no `tempoMaxMin` do setor. |
| `parar` | `setor` | Encerra o setor, se for o atual, ou o tira da fila. |
| `pular` | | Encerra o setor atual e segue a fila. |
| `regarAgora` | `setor` (da fila) | Passa na frente sem desligar a bomba. O que rega volta para o começo da fila com o tempo que faltava. |
| `mover` | `setor`, `posicoes` (-8 a 8, menos 0) | Sobe (negativo) ou desce um setor que espera na fila. |
| `ajustarTempo` | `setor`, `minutos` (-240 a 240, menos 0) | Acrescenta ou tira tempo do setor que rega ou que espera. Tirar para em 1 min; aumentar para no `tempoMaxMin`, contando o que já regou. |
| `pararTudo` | | Esvazia a fila, encerra o setor atual e descarta programas em espera, a retomada pendente e a rega atrasada. |
| `programa` | `programa` (0 = A, 1 = B, 2 = C) | Põe na fila os setores do programa, com os tempos e o ajuste dele, mesmo que o programa esteja desligado ou hoje não seja dia de rega. |
| `ciclo` | | Ciclo de teste: põe todos os setores ativos na fila, cada um com a duração padrão. |
| `chuva` | `dias` (0 a 14) | Pausa a agenda por esse número de dias. 0 cancela a pausa. Não afeta o que for ligado na mão. |
| `acertarHora` | `hora` (`AAAA-MM-DDTHH:MM:SS`, hora local) | Acerta o RTC pela hora do aparelho que abriu a página. |
| `retomar` | | Durante a espera depois de uma queda de energia: retoma a rega agora. |
| `cancelarRetomada` | | Durante a espera: desiste de retomar a rega. |
| `recuperar` | | Com uma rega atrasada esperando (ver `recuperacao`): começa agora. |
| `cancelarRecuperacao` | | Desiste da rega atrasada. |
| `enviarDrive` | | Envia ao Drive o registro de hoje até o momento, sem marcar o dia como enviado. O resultado aparece nos eventos. Precisa do envio ligado e do Wi-Fi da casa. |
| `testarAlerta` | | Manda um aviso de teste (e-mail e, se ligado no script, Telegram). Precisa dos alertas ligados e do Wi-Fi da casa; o resultado aparece em `sistema.alertas`. |
| `dispensarAviso` | | Fecha o aviso do pluviômetro. |
| `soloCheio` | — | Põe o saldo de todos os setores na capacidade do solo e o balanço volta a valer (instalação, ou chuva que o pluviômetro não mediu). |
| `reiniciar` | | Reinicia o ESP. A rega em andamento volta depois da espera, se a retomada estiver ligada (RF13). |

Resposta: `200 {"ok": true}`, ou `400` com o motivo em texto (por exemplo, "Esse setor já está na fila"). A página mostra esse texto.

## Configuração

`GET /api/config` devolve tudo o que pode ser ajustado. `PUT /api/config` (exige sessão) recebe o objeto inteiro e grava na NVS.

```json
{
  "balancoHidrico": true, "adiarPorChuva": true, "chuvaAdiarMm": 5,
  "programas": [
    {
      "ativo": true,
      "inicios": ["05:00", null, null, null],
      "modo": "semana", "dias": [1,1,1,1,1,1,1],
      "intervaloDias": 2, "inicioIntervalo": "2026-11-13",
      "minutos": [0, 40, 0, 40, 0, 40, 0, 40],
      "ajustePct": 100
    }
  ],
  "retomada": { "ativa": true, "esperaMin": 10, "limiteMin": 120, "recuperar": true, "recuperarMin": 180 },
  "bomba": { "usar": true, "atrasoLigarS": 2, "atrasoFecharS": 1, "sobreposicaoS": 2, "pausaEntreSetoresS": 3, "pausaMaxMin": 60 },
  "setores": [
    {
      "nome": "Setor 1", "ativo": true, "tipo": "gotejo",
      "duracaoMin": 35,
      "kc": 1.0, "taxaMmH": 2.5, "eficienciaPct": 90,
      "deficitMinMm": 3, "tempoMaxMin": 60,
      "janela": ["00:00", "23:59"], "fator": 1.0
    }
  ],
  "estacao": { "mmPorBasculada": 0.2, "chuvaEfetivaMinMm": 2, "capacidadeSoloMm": 40, "et0": "internet", "latitude": null, "longitude": null, "ajusteTempC": 0, "climaIntervaloMin": 10 },
  "previsao": {
    "vento": { "ativo": false, "limiteMs": 4, "usarRajada": false, "esperaMaxMin": 120, "esperaExtraMaxMin": 180 },
    "chuva": { "ativo": false, "mm": 5, "horas": 12, "probPct": 70 }
  },
  "anemometro": { "ativo": false, "msPorHz": 0.667 },
  "relogio": { "ntp": true, "fuso": "America/Sao_Paulo" },
  "rede": { "wifiNome": "", "wifiSenha": "", "apNome": "SABIA", "apSenha": "", "apSempre": false },
  "registro": { "drive": false, "driveUrl": "", "envioHoras": 24, "diasNoCartao": 7, "alertas": false },
  "display": { "luzSegundos": 60, "travarComandos": false },
  "seguranca": { "sessaoMin": 30 }
}
```

Regras:
- `programas` tem sempre 3 itens (A, B, C), no modelo da classe `Agenda` do firmware:
  - `inicios`: 4 posições, `"HH:MM"` ou `null`.
  - `modo`: `semana` (usa `dias`), `impares`, `pares` (dia do mês) ou `intervalo` (a cada `intervaloDias`, de 1 a 30, contando de `inicioIntervalo`).
  - `minutos`: 8 posições, de 0 a 180. 0 deixa o setor fora do programa.
  - `ajustePct`: de 5 a 200. O tempo de cada setor é `minutos × ajustePct / 100`, calculado em segundos e cortado no `tempoMaxMin` do setor.
- `dias` começa no domingo (índice 0).
- `bomba.pausaMaxMin`: de 5 a 240 (ausente vale 60). Uma rega pausada por mais que isso é parada por completo, como o `pararTudo`, com evento e e-mail de alerta.
- `duracaoMin` do setor é a duração padrão para ligar na mão e para o ciclo de teste. Os tempos da agenda ficam nos programas.
- `registro.envioHoras`: de 0,1 a 168, aceita fração (0,1 h = 6 min). Cada rodada manda os dias encerrados que faltam; com menos de 24 h, manda também o dia de hoje até a hora (sem marcá-lo como enviado; só a falha vai para o histórico).
- `previsao.vento`: nas regas da agenda, um setor de aspersão (`tipo: "aspersao"`) que chega na vez com vento acima de `limiteMs` vai para o fim da fila; se só sobram eles, tudo fica desligado esperando, até `esperaMaxMin`. Depois disso, se a previsão é de vento mais fraco, espera até a hora prevista (no máximo `esperaExtraMaxMin`) e rega; senão, rega já. Para voltar a regar antes, o vento tem de cair 1 m/s abaixo do limite. O vento só é conferido na partida do setor. Ver `lib/Irrigacao/src/Vento.h`.
- `previsao.chuva`: o início automático da agenda é pulado se a soma da chuva prevista nas próximas `horas`, contando só as horas com chance ≥ `probPct`, chega a `mm`.
- `estacao.et0`: `"internet"` (padrão) usa no balanço a ET0 do Open-Meteo, consultada a cada hora com `latitude` e `longitude` preenchidas; no dia sem resposta, vale o sensor. `"sensor"` usa só o sensor (Hargreaves).
- `registro.alertas`: e-mail quando uma rega não acontece (energia voltou tarde, rega não retomada, setor fora da janela), quando a pausa esquecida é parada, no reinício por erro, na bateria do relógio fraca e se um firmware novo voltar para o anterior; e sinal de vida a cada 5 min (`vivo=1&cada=5`). Usa `driveUrl`, mesmo com `drive` desligado. Ver `docs/drive.md`.
- A previsão vem do Open-Meteo, a cada 15 min, com o Wi-Fi da casa e `estacao.latitude` e `estacao.longitude` preenchidas. Sem previsão recente (1 h), nada é segurado nem pulado.
- `anemometro`: conchas com reed no GPIO 13. Ligado, substitui o vento da previsão. Vento médio de 2 min; rajada é a maior média de 3 s em 10 min.
- `estacao.climaIntervaloMin`: 10, 20, 30 ou 60. De quanto em quanto tempo a média do clima (temperatura, umidade, pressão e luz) vai para o registro (linha `T`). Com menos de 60, o `historico?periodo=hoje` traz um ponto por intervalo, com rótulos `HH:MM`; com 60, um por hora (`0h` a `23h`). Ausente vale 10.
- `retomada`: ver `docs/decisoes/2026-11-13-retomada-apos-queda-de-energia.md`. `limiteMin` (0 ou 10 a 4320) e `recuperarMin` (0 ou 10 a 1440) vão em minutos, e a página mostra em horas. **0 é sem limite**: retoma, ou faz a rega perdida do último dia, quando a energia voltar. A rega perdida ainda respeita a janela de cada setor, a chuva e a água no solo.
- **Senhas nunca saem do ESP.** No `GET`, `rede.wifiSenha` e `rede.apSenha` voltam vazias. No `PUT`, uma senha vazia significa "manter a atual".
- O endereço do Apps Script é uma chave (quem o tem escreve na planilha e manda e-mail). Sem sessão, o `GET` traz `registro.driveUrl` vazio e `registro.driveUrlOculto: true`; um `PUT` com essa marca mantém o endereço gravado.
- Para trocar a senha da página, o `PUT` traz `seguranca.novaSenha`. Esse campo não é guardado como texto e não volta no `GET`.
- O firmware guarda o documento inteiro e aplica tudo, menos o `tipo` do setor, que é só informativo.
- `janela` vale para as regas da agenda: o setor só começa dentro dela (o controlador soma o tempo dos setores antes dele para saber a hora). Ligar na mão não respeita a janela.
- `relogio.ntp`: com o Wi-Fi da casa conectado, o relógio é conferido pela internet ao conectar e uma vez por dia. `relogio.fuso` também define o deslocamento do campo `hora` do estado.
- `display.luzSegundos` apaga o conteúdo da tela (0 = nunca); `display.travarComandos` deixa a tela só mostrando o estado. Um setor com `ativo: false` não rega por nenhum caminho (agenda, página, encoder ou serial).
- Trocar algo em `rede` faz o controlador reconectar logo depois de responder.
- O firmware valida tudo de novo (faixas, `duracaoMin` e os `minutos` dos programas ≤ `tempoMaxMin`, senha do AP com 8 caracteres ou mais) e responde `400` com o motivo se algo estiver errado. A validação da página serve só para ajudar quem está digitando.

## Histórico

`GET /api/historico?periodo=hoje|7d|30d`

```json
{
  "rotulos": ["dom", "seg", "ter"],
  "chuvaMm": [0, 12, 4.2],
  "tempMaxC": [31.0, 29.5, 30.1],
  "tempMinC": [21.0, 20.2, 21.4],
  "et0Mm": [4.1, 3.0, 3.8],
  "umidadePct": [64, 71, 58],
  "pressaoHpa": [1011.2, 1009.5, 1012.0],
  "lux": [88000, 54000, 91000],
  "ventoMs": [2.1, 3.4, null],
  "rajadaMs": [6.0, 8.2, null],
  "regas": [ { "setor": 1, "nome": "Setor 1", "vezes": 6, "minutos": 210 } ],
  "eventos": [ ["sáb 14:20", "Setor 4 iniciou (programa A, 40 min)"] ]
}
```

Em `hoje`, os rótulos seguem `estacao.climaIntervaloMin`: um ponto a cada 10, 20 ou 30 min (`HH:MM`) ou as 24 horas (com 60). `chuvaMm` soma a chuva do intervalo, `tempMaxC` é a máxima dele e `umidadePct`, `pressaoHpa` e `lux` trazem a média gravada no intervalo, e `tempMinC` e `et0Mm` vêm `null`. Nos períodos de dias, `umidadePct` e `pressaoHpa` são as médias do dia e `lux` é a luz máxima do dia.

`ventoMs` e `rajadaMs` só têm valor com o anemômetro ligado (o vento da previsão não é gravado): em `hoje`, média e maior rajada de cada intervalo; nos dias, vento médio e maior rajada do dia. O CSV de clima leva as duas colunas.

Nos períodos de 7 e 30 dias, os rótulos são o dia da semana ou o dia do mês, e um dia sem leitura vem `null` em `tempMaxC`, `tempMinC` e `et0Mm`. `regas` só traz os setores que regaram. `eventos` traz os mais recentes de hoje, como `["14:20", "Setor 4 regou 40 min"]`.

Sem relógio (RTC) o controlador não sabe a data e não grava o registro: todas as listas vêm vazias e o CSV responde `404`.

`GET /api/csv?tipo=chuva|clima|regas&periodo=...` devolve um CSV com `;` como separador e vírgula decimal, que abre direto no Excel em português.

## Atualizar o firmware

`POST /api/firmware` (com sessão), `multipart/form-data` com o `firmware.bin`. O arquivo vai para a outra partição de programa (OTA) e só vira a de boot se chegar inteiro e conferido; senão nada muda. No fim, a rega em andamento para e o ESP reinicia. Ajustes, senha e registro ficam. O firmware novo só é confirmado depois de 5 minutos funcionando (ver `sistema.firmwareConfirmaS`); se reiniciar antes, o bootloader volta para o anterior. O `sabia-n16r8-completo.bin` é recusado (ele começa no bootloader e é só para o cabo USB, em 0x0).
