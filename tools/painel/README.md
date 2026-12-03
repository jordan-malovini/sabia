# Painel no computador

`painel.py` lê as planilhas que o SABIÁ manda ao Drive e monta um painel em HTML: tempo regando, chuva, temperatura, umidade, pressão, luz e eventos.

1. Instale o [Python 3](https://www.python.org/downloads/) (não precisa de nenhuma biblioteca a mais).
2. No Google Drive, abra a planilha da semana e use **Arquivo → Fazer download → Microsoft Excel (.xlsx)**.
3. Dê dois cliques em `painel.py` e escolha um ou mais arquivos. Ou pelo terminal: `python painel.py "SABIA 2026-S49.xlsx"`.

O resultado é o `painel_sabia.html`, na mesma pasta da primeira planilha, aberto no navegador. Funciona sem internet.
