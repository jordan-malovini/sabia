/**
 * SABIÁ - recebe o registro do controlador e grava no Google Drive.
 *
 * O controlador manda, uma vez por dia encerrado, o arquivo CSV daquele dia
 * (POST com o texto no corpo e ?dia=AAAA-MM-DD no endereço). Este script
 * grava as linhas numa planilha por semana, dentro da pasta "SABIA" do Drive
 * de quem publicou o script, e responde {"ok":true}. O controlador só apaga
 * o arquivo do cartão depois dessa resposta.
 *
 * Reenviar o mesmo dia não duplica: as linhas antigas daquele dia são
 * trocadas pelas novas.
 *
 * Alertas por e-mail (opcional, rode instalarAlertas uma vez) e também pelo
 * Telegram (opcional, rode instalarTelegram):
 * - POST ?alerta=1 com o texto no corpo: manda o texto;
 * - POST ?vivo=1&cada=5: sinal de vida, a cada 5 min. Se faltarem dois seguidos,
 *   sai um aviso, e outro quando voltar. ?vivo=0 desliga essa conferência.
 *
 * Como instalar: docs/drive.md.
 */

const PASTA = "SABIA";
const EMAIL_DESTINO = "";  // vazio: o e-mail da conta que publicou o script
const MINUTOS_SEM_SINAL_PADRAO = 180;  // firmware antigo, que não diz de quanto em quanto tempo manda o sinal
const MAX_ALERTAS_POR_DIA = 12;
const FUSO = "America/Sao_Paulo";
const CABECALHO = ["dia", "tipo", "hora", "valor1", "valor2", "valor3", "valor4", "valor5", "valor6", "valor7"];

function doPost(e) {
  const trava = LockService.getScriptLock();
  try {
    trava.waitLock(20000);
    const pedido = e.parameter || {};
    const texto = (e.postData && e.postData.contents) || "";
    if (pedido.vivo !== undefined) return responder(receberSinal(pedido.vivo !== "0", Number(pedido.cada) || 0));
    if (pedido.alerta !== undefined) return responder(receberAlerta(texto));
    const dia = String(pedido.dia || "");
    if (!/^\d{4}-\d{2}-\d{2}$/.test(dia)) return responder({ ok: false, erro: "dia invalido" });
    registrarContato();
    const linhas = texto.split(/\r?\n/).filter(function (l) { return l.length > 0; }).map(function (l) { return linhaParaCelulas(dia, l); });

    const aba = abaDaSemana(dia);
    apagarDia(aba, dia);
    if (linhas.length > 0) aba.getRange(aba.getLastRow() + 1, 1, linhas.length, CABECALHO.length).setValues(linhas);
    return responder({ ok: true, linhas: linhas.length });
  } catch (erro) {
    return responder({ ok: false, erro: String(erro) });
  } finally {
    trava.releaseLock();
  }
}

// ---------------------------------------------------------------------------
// Alertas
// ---------------------------------------------------------------------------

// Rode uma vez pelo editor (botão "Executar"): pede as autorizações, cria a
// conferência a cada 5 minutos e manda um e-mail de teste.
function instalarAlertas() {
  ScriptApp.requireAllScopes(ScriptApp.AuthMode.FULL);  // se alguma permissão ficou de fora, o Google pede de novo
  criarConferencia();
  mandarEmail("SABIA: alertas instalados",
    "Este é o e-mail que vai receber os avisos do SABIÁ.\n" +
    "Falta implantar a nova versão do script e ligar os alertas na página.");
}

// Rode pelo editor depois de guardar o token do bot na propriedade TELEGRAM_TOKEN
// (Configurações do projeto > Propriedades do script) e de mandar um "oi" para o bot.
// O token não vai no código, porque o código é público.
function instalarTelegram() {
  ScriptApp.requireAllScopes(ScriptApp.AuthMode.FULL);
  const guardado = PropertiesService.getScriptProperties();
  const token = String(guardado.getProperty("TELEGRAM_TOKEN") || "").trim();
  if (!token) throw new Error("Falta a propriedade TELEGRAM_TOKEN (Configurações do projeto > Propriedades do script).");
  if (!/^\d+:[\w-]+$/.test(token)) throw new Error("TELEGRAM_TOKEN não parece um token. Deixe só o que o BotFather mandou (números, dois-pontos e letras), sem aspas, espaços nem outro texto.");
  const conversa = chamarTelegram(token, "getUpdates", {}).result
    .map(function (u) { return u.message && u.message.chat; })
    .filter(function (c) { return c && c.type === "private"; })
    .pop();
  if (conversa) guardado.setProperty("TELEGRAM_CHAT", String(conversa.id));
  else if (!guardado.getProperty("TELEGRAM_CHAT")) throw new Error("Nenhuma mensagem para o bot: abra o bot no Telegram, mande um oi e rode de novo.");
  criarConferencia();
  mandarTelegram("SABIA: avisos no Telegram instalados.");
  if (conversa) console.log("Os avisos vão para " + (conversa.first_name || conversa.username || conversa.id));
}

function criarConferencia() {
  ScriptApp.getProjectTriggers().forEach(function (g) {
    if (g.getHandlerFunction() === "vigiar") ScriptApp.deleteTrigger(g);
  });
  ScriptApp.newTrigger("vigiar").timeBased().everyMinutes(5).create();
}

// A cada 5 minutos: o controlador parou de dar sinal?
function vigiar() {
  const trava = LockService.getScriptLock();
  trava.waitLock(20000);
  try {
    const guardado = PropertiesService.getScriptProperties();
    if (!guardado.getProperty("monitorar") || guardado.getProperty("avisado")) return;
    const ultimo = Number(guardado.getProperty("ultimoContato") || 0);
    const cada = Number(guardado.getProperty("cada") || 0);
    const limiteMin = cada > 0 ? 2 * cada + 2 : MINUTOS_SEM_SINAL_PADRAO;  // tolera um sinal perdido
    if (!ultimo || Date.now() - ultimo < limiteMin * 60000) return;
    avisar("SABIA sem dar sinal",
      "O controlador não fala com o Google desde " + dataHora(ultimo) + ".\n" +
      "Pode ser falta de energia, internet fora ou o próprio controlador.\n" +
      "Se choveu pouco, confira as regas.");
    guardado.setProperty("avisado", "1");  // só depois de o aviso sair: se falhar, tenta de novo
  } finally {
    trava.releaseLock();
  }
}

// Qualquer contato do controlador conta. Se ele tinha sumido, avisa que voltou.
function registrarContato() {
  const guardado = PropertiesService.getScriptProperties();
  const antes = Number(guardado.getProperty("ultimoContato") || 0);
  guardado.setProperty("ultimoContato", String(Date.now()));
  if (!guardado.getProperty("avisado")) return;
  try {
    avisar("SABIA voltou a dar sinal",
      "O controlador voltou a falar com o Google em " + dataHora(Date.now()) +
      (antes ? ", depois de uns " + duracao(Date.now() - antes) : "") + ".\n" +
      "Confira na página se alguma rega ficou para trás.");
    guardado.deleteProperty("avisado");
  } catch (erro) {
    console.error(erro);  // o envio do registro não pode falhar por causa do aviso
  }
}

function receberSinal(monitorar, cada) {
  const guardado = PropertiesService.getScriptProperties();
  if (!monitorar) {
    guardado.deleteProperty("monitorar");
    guardado.deleteProperty("avisado");
    return { ok: true };
  }
  guardado.setProperty("monitorar", "1");
  if (cada > 0) guardado.setProperty("cada", String(cada));
  else guardado.deleteProperty("cada");
  registrarContato();
  return { ok: true };
}

function receberAlerta(texto) {
  registrarContato();
  const corpo = String(texto).trim().slice(0, 1000);
  if (!corpo) return { ok: false, erro: "alerta vazio" };
  const guardado = PropertiesService.getScriptProperties();
  const agora = Date.now();
  // O mesmo aviso de novo em menos de 1 h (o controlador não ouviu a resposta): não repete.
  if (guardado.getProperty("alertaTexto") === corpo && agora - Number(guardado.getProperty("alertaHora")) < 3600000) {
    return { ok: true, repetido: true };
  }
  const hoje = Utilities.formatDate(new Date(agora), FUSO, "yyyy-MM-dd");
  const conta = String(guardado.getProperty("alertasDoDia") || "").split(":");
  const enviados = conta[0] === hoje ? Number(conta[1]) : 0;
  if (enviados >= MAX_ALERTAS_POR_DIA) return { ok: true, limite: true };
  avisar("SABIA: aviso do controlador", corpo + "\n\nDetalhes na página do SABIÁ, em Histórico.");
  guardado.setProperty("alertaTexto", corpo);
  guardado.setProperty("alertaHora", String(agora));
  guardado.setProperty("alertasDoDia", hoje + ":" + (enviados + 1));
  return { ok: true };
}

// E-mail e, se configurado, Telegram. Só dá erro (para tentar de novo) se nenhum dos dois sair.
function avisar(assunto, corpo) {
  let noTelegram = false;
  try {
    noTelegram = mandarTelegram(assunto + "\n" + corpo);
  } catch (erro) {
    console.error(erro);
  }
  try {
    mandarEmail(assunto, corpo);
  } catch (erro) {
    if (!noTelegram) throw erro;
    console.error(erro);
  }
}

// true se mandou; false se o Telegram não foi configurado.
function mandarTelegram(texto) {
  const guardado = PropertiesService.getScriptProperties();
  const token = String(guardado.getProperty("TELEGRAM_TOKEN") || "").trim();
  const chat = guardado.getProperty("TELEGRAM_CHAT");
  if (!token || !chat) return false;
  chamarTelegram(token, "sendMessage", { chat_id: chat, text: texto.slice(0, 4000) });  // o Telegram aceita até 4096
  return true;
}

function chamarTelegram(token, metodo, dados) {
  let resposta;
  try {
    resposta = JSON.parse(UrlFetchApp.fetch("https://api.telegram.org/bot" + token + "/" + metodo,
      { method: "post", contentType: "application/json", payload: JSON.stringify(dados), muteHttpExceptions: true }).getContentText());
  } catch (erro) {
    // O erro original pode trazer o endereço, com o token: ele sai escondido.
    let motivo = String(erro).split(token).join("***");
    const segredo = token.split(":")[1];
    if (segredo) motivo = motivo.split(segredo).join("***");
    throw new Error("Telegram sem resposta: " + motivo);
  }
  if (!resposta.ok) throw new Error("Telegram recusou: " + resposta.description);
  return resposta;
}

function mandarEmail(assunto, corpo) {
  MailApp.sendEmail(EMAIL_DESTINO || Session.getEffectiveUser().getEmail(), assunto, corpo);
}

function duracao(ms) {
  const min = Math.round(ms / 60000);
  return min < 90 ? min + " min" : Math.round(min / 60) + " h";
}

function dataHora(ms) {
  return Utilities.formatDate(new Date(ms), FUSO, "dd/MM 'às' HH:mm");
}

// Abrir o endereço no navegador mostra se o script está no ar.
function doGet() {
  return responder({ ok: true, servico: "SABIA" });
}

function responder(objeto) {
  return ContentService.createTextOutput(JSON.stringify(objeto)).setMimeType(ContentService.MimeType.JSON);
}

// "C;13:10;0.4" -> [dia, "chuva", "13:10", 0.4, "", "", "", ""]
function linhaParaCelulas(dia, linha) {
  const TIPOS = { C: "chuva", T: "clima", R: "rega", E: "evento" };
  const campos = linha.split(";");
  const tipo = campos[0];
  let valores = campos.slice(2);
  if (tipo === "E") valores = [valores.join(";")];  // o texto do evento pode ter ponto e vírgula
  const celulas = [dia, TIPOS[tipo] || tipo, campos[1] || ""];
  for (let i = 0; i < CABECALHO.length - 3; i++) {
    const v = valores[i];
    if (v === undefined || v === "") celulas.push("");
    else if (tipo !== "E" && !isNaN(Number(v))) celulas.push(Number(v));
    else celulas.push("'" + v);  // texto puro: não deixa a planilha ler como fórmula
  }
  return celulas;
}

function abaDaSemana(dia) {
  const partes = dia.split("-").map(Number);
  const data = new Date(partes[0], partes[1] - 1, partes[2]);
  const nome = "SABIA " + anoSemana(data);
  const pastas = DriveApp.getFoldersByName(PASTA);
  const pasta = pastas.hasNext() ? pastas.next() : DriveApp.createFolder(PASTA);
  const arquivos = pasta.getFilesByName(nome);
  let planilha;
  if (arquivos.hasNext()) {
    planilha = SpreadsheetApp.open(arquivos.next());
  } else {
    planilha = SpreadsheetApp.create(nome);
    DriveApp.getFileById(planilha.getId()).moveTo(pasta);
  }
  const aba = planilha.getSheets()[0];
  if (aba.getLastRow() === 0) {
    aba.appendRow(CABECALHO);
    aba.setFrozenRows(1);
    aba.getRange("A:A").setNumberFormat("@");  // a data fica como texto, para comparar ao reenviar
    aba.getRange("C:C").setNumberFormat("@");
  }
  return aba;
}

// Semana ISO: "2026-S46".
function anoSemana(data) {
  const d = new Date(Date.UTC(data.getFullYear(), data.getMonth(), data.getDate()));
  const diaDaSemana = d.getUTCDay() || 7;
  d.setUTCDate(d.getUTCDate() + 4 - diaDaSemana);
  const inicioDoAno = new Date(Date.UTC(d.getUTCFullYear(), 0, 1));
  const semana = Math.ceil(((d - inicioDoAno) / 86400000 + 1) / 7);
  return d.getUTCFullYear() + "-S" + (semana < 10 ? "0" : "") + semana;
}

function apagarDia(aba, dia) {
  const ultima = aba.getLastRow();
  if (ultima < 2) return;
  const dias = aba.getRange(2, 1, ultima - 1, 1).getDisplayValues();
  // De baixo para cima, em blocos, para os números das linhas não mudarem no caminho.
  let fim = -1;
  for (let i = dias.length - 1; i >= -1; i--) {
    const igual = i >= 0 && dias[i][0] === dia;
    if (igual && fim < 0) fim = i;
    if (!igual && fim >= 0) {
      aba.deleteRows(i + 3, fim - i);
      fim = -1;
    }
  }
}
