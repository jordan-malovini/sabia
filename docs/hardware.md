# Hardware

Revisão atual: **Rev A** (protoboard)

## Componentes

| Item | Especificação |
| --- | --- |
| Microcontrolador | ESP32-S3 com PSRAM octal (série R8), Wi-Fi e Bluetooth integrados |
| Saídas | Placa de 16 relés, 5 V, com conversor interno para 12 V nas bobinas; 9 usados (8 setores e a bomba) |
| Alimentação | Fonte de 5 V e 10 A; ESP e placa de relés em 5 V; sensores em 3,3 V |
| Tempo | RTC DS3231 (I2C), com pilha |
| Display | LCD gráfico 128x64 (12864B-V2.3, ST7920) em modo serial, com backlight |
| Entrada local | Encoder rotativo com botão |
| Clima | BME280 ou BMP280 (módulo HW-611; temperatura e pressão, e umidade só no BME280) e VEML7700 (luz), ambos em I2C. O firmware reconhece o chip sozinho. |
| Chuva | Pluviômetro basculante impresso em 3D, com reed switch; cerca de 0,2 mm por basculada, a calibrar |
| Armazenamento | LittleFS (flash do ESP) e cartão microSD (SPI) |
| Nuvem (opcional) | Planilhas no Google Drive, via Google Apps Script |
| Caixa | Impressa em 3D (PETG ou ASA), com seções internas e tampa com dobradiça |

## Topologia de alimentação

```
Rede --> Fonte 5 V 10 A --> Fusível (3 A) --> TVS --> Distribuição de 5 V e GND
                                                      |--> ESP32-S3
                                                      |--> Placa de relés
                                                      |--> Display (VCC e backlight)
                                                      |--> Módulo SD
ESP32-S3 3V3 --> RTC, BME280/BMP280 (VCC e CSB), VEML7700, encoder e pull-up do reed
GND em comum para todos os módulos
```

O mapa de pinos está em [mapa-de-pinos.md](mapa-de-pinos.md).

## Detalhes de ligação

- **Reed do pluviômetro:** pull-up de 10 kΩ ao 3V3, capacitor de 100 nF ao GND e resistor de 1 kΩ em série, perto do ESP. Cabo trançado ou blindado, com até 3 m.
- **Display:** alimentado em 5 V. O sinal de 3,3 V do ESP é testado direto, e um conversor de nível de 4 canais só entra se for necessário.
- **Relés:** GND em comum com o ESP. As entradas da placa são ativas em nível baixo, e o sinal passa por **conversores de nível bidirecionais** (3,3 V do ESP para 5 V da placa), nos 9 sinais. Não usar open-drain direto no ESP, que não é feito para 5 V. Se a placa acionar algum relé durante o reset do ESP, entram pull-ups externos de 10 kΩ nas entradas dela, para que os pinos não fiquem flutuando.
- **Encoder:** capacitor de 100 nF do pino ao GND em A, B e no botão.
- **Alimentação:** capacitor de 470 µF perto do ESP para absorver o ruído do conversor da placa de relés.
- **Distribuição:** placa de expansão com bornes para 5 V, 3V3 e GND, sem emendas.

## Ligação de cada módulo

Os módulos I2C dividem o mesmo barramento: **SDA no GPIO 21** e **SCL no GPIO 9**, todos em 3,3 V. Desligue o USB antes de trocar fios: arrancar um módulo com tudo ligado pode travar o barramento (o watchdog reinicia o ESP depois de 15 s). Os nomes e a ordem dos pinos mudam de um fabricante para outro, então siga os **nomes impressos** em cada placa.

### RTC DS3231 (endereços 0x68 e 0x57)

| Módulo | ESP |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO 21 |
| SCL | GPIO 9 |
| 32K, SQW | soltos |

O 0x57 é a memória EEPROM da mesma placa.

### BME280 / BMP280, módulo HW-611 (0x76)

| Módulo | ESP |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SCL | GPIO 9 |
| SDA | GPIO 21 |
| CSB | 3V3 (deixa o chip em I2C) |
| SDO | GND (endereço 0x76; no 3V3 vira 0x77) |

O firmware lê o ID do chip: 0x60 é BME280 (com umidade), 0x58 é BMP280 (sem umidade). O da Rev A é BME280.

### VEML7700, sensor de luz (0x10)

| Módulo | ESP |
| --- | --- |
| VIN | 3V3 |
| GND | GND |
| SDA | GPIO 21 |
| SCL | GPIO 9 |
| 3Vo, INT | soltos (3Vo é saída do regulador da placa) |

Nunca ligue o VIN e o GND invertidos. Se a placa não tiver regulador, não ligue o VIN no 5V (o chip aguenta até 3,6 V).

### Cartão microSD (SPI próprio, HSPI)

| Módulo | ESP |
| --- | --- |
| VCC | 5V se a placa tiver regulador (AMS1117); 3V3 se não tiver |
| GND | GND |
| CS | GPIO 38 |
| SCK (CLK) | GPIO 39 |
| MISO (DO) | GPIO 40 |
| MOSI (DI) | GPIO 41 |

Cartão formatado em FAT32. No boot, o serial mostra `Registro: cartao SD`.

### Display 12864 (ST7920) em modo serial

| Display | ESP |
| --- | --- |
| 1 GND | GND |
| 2 VCC | 5V |
| 3 V0 | meio de um potenciômetro de 10 kΩ entre 3V3 (ou 5V) e GND, se o contraste não for fixo |
| 4 RS | GPIO 10 |
| 5 R/W | GPIO 11 |
| 6 E | GPIO 12 |
| 15 PSB | GND (modo serial) |
| 17 RST | 3V3 ou 5V |
| 19 BLA | 3V3 (backlight azul) |
| 20 BLK | GND |

No 12864-21M V1.5, o pino 1 é o GND, à direita olhando por trás, e o lugar do trimpot de contraste (RU1) vem vazio. O display usa SPI de hardware a 500 kHz.

### Pluviômetro e encoder

| Peça | ESP |
| --- | --- |
| Reed do pluviômetro | GPIO 14 e GND (pull-up de 10 kΩ e capacitor de 100 nF, ver acima) |
| Encoder A, B, botão | GPIO 1, 2, 42; comum no GND |

Para testar sem o pluviômetro, encoste um fio do GPIO 14 no GND: cada toque vale uma basculada. A página `http://192.168.4.1/teste-pinos` testa os pinos de sinal do mesmo jeito.

## Estrutura física

- **Caixa do controlador**, impressa em 3D: seção da placa de relés na parte de baixo, com as saídas dos cabos para baixo; seção da fonte, com a rede separada do resto; seção do ESP e do RTC. A tampa tem dobradiça, display e encoder.
- **Pluviômetro**, impresso em PETG ou ASA, com tela no funil, ímã de 5x2 mm e parafusos de calibração.
- **Abrigo anti-radiação do BME280**, à sombra, a 1,5 a 2 m do chão.
- **Caixa do sensor de luz**, com janela de acrílico leitoso, vedada.

## Proteções e segurança elétrica

- Fusível de 3 A na saída de 5 V para proteger a fiação, já que a fonte entrega até 10 A, e diodo TVS contra picos.
- Fusível de 2 A retardado na entrada da rede, antes da fonte, num porta-fusível de linha dentro da caixa (ver `docs/caixa.md`).
- Fonte com aterramento, bornes da rede cobertos e cabo com alívio de tração.
- Conferir a corrente de partida da bomba e usar uma contatora se o relé não aguentar.
- Cabos externos resistentes a UV, emendas seladas e curva de pingar antes de cada entrada.

As proteções de software (saídas desligadas no boot, watchdog, tempo máximo e janela de horário) estão em [arquitetura.md](arquitetura.md#princípios).
