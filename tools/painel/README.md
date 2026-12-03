# Painel no computador

`painel.py` lê as planilhas que o SABIÁ manda ao Drive e monta um painel em HTML: tempo regando, chuva, temperatura, umidade, pressão, luz e eventos.

1. Instale o [Python 3](https://www.python.org/downloads/) (não precisa de nenhuma biblioteca a mais).
2. No Google Drive, abra a planilha da semana e use **Arquivo → Fazer download → Microsoft Excel (.xlsx)**.
3. Dê dois cliques em `painel.py` e escolha um ou mais arquivos. Ou pelo terminal: `python painel.py "SABIA 2026-S49.xlsx"`.

O resultado é o `painel_sabia.html`, na mesma pasta da primeira planilha, aberto no navegador. Os gráficos funcionam sem internet.

No painel, escolha **Dia**, **Semana**, **Mês** ou **Tudo** e use as setas para andar no tempo. Até uma semana os gráficos mostram um ponto por hora; acima disso, um resumo por dia. No Dia aparecem as 24 horas e no Mês todos os dias. Passe o mouse num gráfico para ver os valores.

**Previsão do tempo:** digite a cidade, ou a latitude e a longitude do sítio, e clique em **Ver previsão**. O local fica lembrado no navegador. Os dados são da [Open-Meteo](https://open-meteo.com/), sem chave, no plano para uso não comercial, e o local digitado é enviado a esse serviço.
