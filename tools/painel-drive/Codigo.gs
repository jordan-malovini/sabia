/**
 * SABIÁ - painel na web, lendo as planilhas da pasta "SABIA" do Drive.
 *
 * É um projeto do Apps Script SEPARADO do que recebe os dados
 * (tools/drive/Codigo.gs). Implantar com acesso "Somente eu".
 * Só lê as planilhas, não muda nada nelas. Como instalar: README.md.
 */

const PASTA = "SABIA";

function doGet() {
  const dados = lerDados();
  if (dados.dias.length === 0) {
    return HtmlService.createHtmlOutput("Nenhum dado encontrado na pasta " + PASTA + " deste Drive.");
  }
  // "<" escapado: o texto de um evento não pode fechar o <script>.
  const texto = JSON.stringify(dados).replace(/</g, "\\u003c");
  const pagina = HtmlService.createHtmlOutputFromFile("Painel").getContent()
    .replace("__DADOS__", function () { return texto; });
  return HtmlService.createHtmlOutput(pagina)
    .setTitle("Painel SABIÁ")
    .addMetaTag("viewport", "width=device-width, initial-scale=1");
}

function lerDados() {
  const r = { dias: [], chuva: {}, clima: [], regas: [], eventos: [] };
  const pastas = DriveApp.getFoldersByName(PASTA);
  if (!pastas.hasNext()) return r;
  const arquivos = pastas.next().getFilesByType(MimeType.GOOGLE_SHEETS);
  while (arquivos.hasNext()) {
    const arquivo = arquivos.next();
    if (arquivo.getName().indexOf("SABIA ") !== 0) continue;
    const linhas = SpreadsheetApp.open(arquivo).getSheets()[0].getDataRange().getValues();
    linhas.forEach(function (linha) { somarLinha(r, linha); });
  }
  r.dias = Object.keys(r.chuva).sort();
  const porHora = function (a, b) { return (a[0] + a[1]) < (b[0] + b[1]) ? -1 : 1; };
  r.clima.sort(porHora);
  r.eventos.sort(porHora);
  return r;
}

function somarLinha(r, linha) {
  const dia = String(linha[0]);
  if (!/^\d{4}-\d{2}-\d{2}$/.test(dia)) return;  // cabeçalho ou linha estranha
  const tipo = linha[1], hora = String(linha[2]);
  const numero = function (v) { return v === "" || v === undefined || isNaN(Number(v)) ? null : Number(v); };
  if (!(dia in r.chuva)) r.chuva[dia] = 0;
  if (tipo === "chuva") r.chuva[dia] += numero(linha[3]) || 0;
  else if (tipo === "clima") r.clima.push([dia, hora, [3, 4, 5, 6, 7, 8, 9].map(function (i) { return numero(linha[i]); })]);
  else if (tipo === "rega") {
    const setor = numero(linha[3]), segundos = numero(linha[4]);
    if (setor !== null && segundos !== null) r.regas.push([dia, setor, segundos / 60]);
  } else if (tipo === "evento") r.eventos.push([dia, hora, String(linha[3]).replace(/^'/, "")]);
}
