# ET0 da internet como padrão

**Data:** 24/12/2026

## Contexto
O sensor de clima está dentro da caixa do controlador, que esquenta no sol. A máxima sai de 37 a 40 °C e a ET0 por Hargreaves fica em 7 a 8 mm/dia, o que derruba o saldo de água no solo mais do que se vê no campo.

## Decisão
O balanço usa a ET0 diária do Open-Meteo (FAO-56), consultada a cada hora. O sensor vira o plano B (dia sem internet) e continua como opção nos ajustes.

## Consequências
- Precisa de latitude e longitude preenchidas.
- A ET0 da internet é de uma grade de vários quilômetros, não do cafezal ou do cacaueiro em si. Quando o sensor estiver do lado de fora, com abrigo, vale comparar os dois.
- O balanço continua só encurtando ou pulando a rega.
