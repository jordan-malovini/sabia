# Painel na web, direto do Drive

Mesmo painel do [`painel.py`](../painel/README.md), aberto por um link no celular ou no computador. Lê as planilhas da pasta `SABIA` cada vez que a página é aberta.

## Instalar (uma vez)

Use a **mesma conta do Google** que recebe os dados.

1. Em [script.google.com](https://script.google.com), clique em **Novo projeto** e dê o nome `SABIA Painel`. É um projeto separado do que recebe os dados.
2. No `Código.gs`, apague tudo e cole o conteúdo de `Codigo.gs`.
3. Clique no **+** ao lado de "Arquivos", escolha **HTML** e dê o nome `Painel` (sem `.html`). Apague tudo e cole o conteúdo de `Painel.html`.
4. Salve e clique em **Implantar → Nova implantação → App da Web**.
5. "Executar como": **Eu**. "Quem pode acessar": **Somente eu**.
6. Autorize o acesso e abra o URL do app da Web. Salve nos favoritos.

## Cuidados

- Mantenha o acesso em **Somente eu**: com "Qualquer pessoa", quem tivesse o link veria os dados.
- Se o navegador tiver várias contas do Google e a página não abrir, use uma janela só com a conta do projeto.
- Depois de mudar o código, publique em **Implantar → Gerenciar implantações → Editar → Nova versão**.
- `Painel.html` é gerado: não edite à mão. Mude o `painel.py` e rode `python gerar.py`.
