# Decisão: fazer a rega perdida numa queda de energia

**Data:** 24 de dezembro de 2026

## Contexto

A retomada (13/11) só cuida da rega que já tinha começado. Se a energia caía antes do horário e voltava depois, a agenda não fazia nada ("nada do passado dispara ao ligar") e o dia ficava sem rega. Aconteceu em 22/12: energia fora às 05:30, programa marcado para as 05:50.

## Decisão

A placa grava, uma vez por minuto, o último minuto em que esteve ligada. Ao ligar, já com a hora certa, procura os inícios de programa que caíram nesse intervalo:

- até 3 h depois do horário (ajustável, 10 a 720 min): o programa começa depois da mesma espera da retomada (10 min), quando nada estiver regando;
- mais tarde que isso: não rega, só registra o evento. Evita aspersão no sol forte.

A rega atrasada some se o mesmo programa começar de outro jeito (horário normal, na mão ou ciclo), se mandar parar tudo, se pausar por chuva, ou se o balanço e a previsão mandarem pular. Os ajustes por setor (janela de horário, balanço) continuam valendo. Se a energia cair de novo durante a espera, ela continua guardada.

## Limites

- Na primeira vez depois de instalar esta versão não há marca gravada, então nada é recuperado.
- Sem a hora certa (sem relógio e sem internet, ou RTC sem bateria e sem internet), a placa espera a hora chegar para decidir.
- Um programa que estava na espera de outro (dois programas sobrepostos) quando a energia caiu não é recuperado.

## Custo

Uma gravação por minuto na NVS, cerca de 1.440 por dia. A NVS distribui o desgaste entre as páginas; a vida útil da flash não é um problema nessa taxa.

## Como testar

Na placa: marque um programa para dali a 2 minutos, desligue da tomada, espere passar o horário e ligue. A página e a tela mostram a contagem de 10 min ("Atrasada em ... min").
