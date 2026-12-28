// Testa o e-mail de alerta de tools/drive/Codigo.gs com os serviços do Google imitados.
// Rodar na raiz do repositório: node tests/drive/teste-script.mjs
import { readFileSync } from "node:fs";
import vm from "node:vm";
import assert from "node:assert/strict";

function novoAmbiente() {
  const guardado = new Map(), emails = [], gatilhos = [];
  const amb = {
    agora: Date.UTC(2026, 11, 24, 12, 0), emails, gatilhos, guardado, falharEmail: false,
    telegram: [], conversas: [], falharTelegram: false,
  };
  const contexto = {
    console: { error() {}, log() {} },
    UrlFetchApp: { fetch: (url, o) => {
      if (amb.falharTelegram) throw new Error("Address unavailable: " + url);
      const metodo = url.split("/").pop(), dados = JSON.parse(o.payload);
      let corpo = { ok: true, result: {} };
      if (!url.startsWith("https://api.telegram.org/bot123:abc/")) corpo = { ok: false, description: "Unauthorized" };
      else if (metodo === "getUpdates") corpo.result = amb.conversas.map(chat => ({ message: { chat } }));
      else amb.telegram.push(dados);
      return { getContentText: () => JSON.stringify(corpo) };
    } },
    Date: class extends Date {
      constructor(...a) { super(...(a.length ? a : [amb.agora])); }
      static now() { return amb.agora; }
    },
    LockService: { getScriptLock: () => ({ waitLock() {}, releaseLock() {} }) },
    PropertiesService: { getScriptProperties: () => ({
      getProperty: k => (guardado.has(k) ? guardado.get(k) : null),
      setProperty: (k, v) => guardado.set(k, String(v)),
      deleteProperty: k => guardado.delete(k),
    }) },
    ContentService: { MimeType: { JSON: "json" }, createTextOutput: t => ({ setMimeType: () => JSON.parse(t) }) },
    MailApp: { sendEmail: (para, assunto, corpo) => { if (amb.falharEmail) throw new Error("cota"); emails.push({ para, assunto, corpo }); } },
    Session: { getEffectiveUser: () => ({ getEmail: () => "dono@exemplo.com" }) },
    Utilities: { formatDate: (d, fuso, f) => (f === "yyyy-MM-dd" ? d.toISOString().slice(0, 10) : d.toISOString().slice(5, 16)) },
    ScriptApp: {
      AuthMode: { FULL: "FULL" },
      requireAllScopes: () => {},
      getProjectTriggers: () => [...gatilhos],
      deleteTrigger: g => gatilhos.splice(gatilhos.indexOf(g), 1),
      newTrigger: nome => ({ timeBased: () => ({ everyMinutes: n => ({ create: () => gatilhos.push({ getHandlerFunction: () => nome, minutos: n }) }) }) }),
    },
  };
  vm.createContext(contexto);
  vm.runInContext(readFileSync(new URL("../../tools/drive/Codigo.gs", import.meta.url), "utf8"), contexto);
  amb.post = (parametros, corpo = "") => contexto.doPost({ parameter: parametros, postData: { contents: corpo } });
  amb.vigiar = () => contexto.vigiar();
  amb.instalar = () => contexto.instalarAlertas();
  amb.passar = horas => { amb.agora += horas * 3600000; };
  amb.minutos = n => { amb.agora += n * 60000; };
  amb.telegramPronto = () => { guardado.set("TELEGRAM_TOKEN", "123:abc"); amb.conversas.push({ id: 42, type: "private", first_name: "Jordan" }); contexto.instalarTelegram(); };
  amb.instalarTelegram = () => contexto.instalarTelegram();
  return amb;
}

const testes = {
  "instalar cria um gatilho só e manda o teste"() {
    const a = novoAmbiente();
    a.instalar(); a.instalar();
    assert.equal(a.gatilhos.length, 1);
    assert.equal(a.emails.length, 2);
    assert.equal(a.emails[0].para, "dono@exemplo.com");
  },
  "sem sinal de vida não vigia"() {
    const a = novoAmbiente();
    a.vigiar(); a.passar(10); a.vigiar();
    assert.equal(a.emails.length, 0);
  },
  "sumiu: avisa uma vez, e de novo quando volta"() {
    const a = novoAmbiente();
    assert.equal(a.post({ vivo: "1" }, "vivo").ok, true);
    a.passar(2); a.vigiar();
    assert.equal(a.emails.length, 0);
    a.passar(2); a.vigiar(); a.passar(1); a.vigiar();
    assert.equal(a.emails.length, 1);
    assert.match(a.emails[0].assunto, /sem dar sinal/);
    a.post({ vivo: "1" }, "vivo");
    assert.equal(a.emails.length, 2);
    assert.match(a.emails[1].assunto, /voltou/);
    a.post({ vivo: "1" }, "vivo");
    assert.equal(a.emails.length, 2);
  },
  "desligar o alerta para a vigia"() {
    const a = novoAmbiente();
    a.post({ vivo: "1" }, "vivo");
    a.post({ vivo: "0" }, "vivo");
    a.passar(10); a.vigiar();
    assert.equal(a.emails.length, 0);
  },
  "se o e-mail falhar, a vigia tenta de novo"() {
    const a = novoAmbiente();
    a.post({ vivo: "1" }, "vivo");
    a.passar(5); a.falharEmail = true;
    assert.throws(() => a.vigiar());
    a.falharEmail = false; a.passar(1); a.vigiar();
    assert.equal(a.emails.length, 1);
  },
  "alerta vai por e-mail, sem repetir o mesmo"() {
    const a = novoAmbiente();
    const texto = "24/12 07:16 - Rega das 05:50 nao feita: energia voltou tarde\n";
    assert.equal(a.post({ alerta: "1" }, texto).ok, true);
    assert.equal(a.post({ alerta: "1" }, texto).repetido, true);
    assert.equal(a.emails.length, 1);
    assert.match(a.emails[0].corpo, /energia voltou tarde/);
    a.passar(2); a.post({ alerta: "1" }, texto);
    assert.equal(a.emails.length, 2);
    assert.equal(a.post({ alerta: "1" }, "  ").ok, false);
  },
  "limite de alertas por dia"() {
    const a = novoAmbiente();
    for (let i = 0; i < 20; i++) a.post({ alerta: "1" }, "aviso " + i);
    assert.equal(a.emails.length, 12);
    a.passar(24); a.post({ alerta: "1" }, "outro dia");
    assert.equal(a.emails.length, 13);
  },
  "sinal a cada 5 min: avisa depois de dois perdidos"() {
    const a = novoAmbiente();
    a.post({ vivo: "1", cada: "5" }, "vivo");
    a.minutos(10); a.vigiar();
    assert.equal(a.emails.length, 0);
    a.minutos(3); a.vigiar();
    assert.equal(a.emails.length, 1);
    a.minutos(30); a.post({ vivo: "1", cada: "5" }, "vivo");
    assert.match(a.emails[1].corpo, /depois de uns 43 min/);
  },
  "telegram: instala, guarda a conversa e recebe os avisos junto com o e-mail"() {
    const a = novoAmbiente();
    assert.throws(() => a.instalarTelegram(), /TELEGRAM_TOKEN/);
    a.guardado.set("TELEGRAM_TOKEN", "123:abc");
    assert.throws(() => a.instalarTelegram(), /mande um oi/);
    a.conversas.push({ id: 7, type: "group" }, { id: 42, type: "private", first_name: "Jordan" });
    a.instalarTelegram();
    assert.equal(a.guardado.get("TELEGRAM_CHAT"), "42");
    assert.equal(a.gatilhos.length, 1);
    assert.equal(a.gatilhos[0].minutos, 5);
    assert.equal(a.telegram.length, 1);
    a.post({ alerta: "1" }, "Rega nao feita");
    assert.equal(a.telegram.length, 2);
    assert.match(a.telegram[1].text, /Rega nao feita/);
    assert.equal(a.telegram[1].chat_id, "42");
    assert.equal(a.emails.length, 1);
  },
  "telegram fora não derruba o e-mail, e o token não aparece no erro"() {
    const a = novoAmbiente();
    a.telegramPronto();
    a.falharTelegram = true;
    assert.equal(a.post({ alerta: "1" }, "aviso").ok, true);
    assert.equal(a.emails.length, 1);
    a.falharEmail = true;
    const r = a.post({ alerta: "1" }, "outro aviso");
    assert.equal(r.ok, false);
    assert.doesNotMatch(r.erro, /123:abc/);
    assert.throws(() => a.instalarTelegram(), e => !/123:abc/.test(e.message));
  },
  "telegram: o erro diz o motivo, sem o token"() {
    const a = novoAmbiente();
    a.guardado.set("TELEGRAM_TOKEN", "o token é 123:abc");
    assert.throws(() => a.instalarTelegram(), /não parece um token/);
    a.guardado.set("TELEGRAM_TOKEN", "123:abc");
    a.falharTelegram = true;
    assert.throws(() => a.instalarTelegram(), e => /Address unavailable/.test(e.message) && !/abc/.test(e.message));
  },
  "sem e-mail, o telegram basta"() {
    const a = novoAmbiente();
    a.telegramPronto();
    a.falharEmail = true;
    assert.equal(a.post({ alerta: "1" }, "aviso").ok, true);
    assert.equal(a.telegram.length, 2);
  },
  "envio do dia continua recusando dia inválido"() {
    const a = novoAmbiente();
    assert.equal(a.post({}, "x").ok, false);
  },
};

let falhas = 0;
for (const [nome, teste] of Object.entries(testes)) {
  try { teste(); console.log("ok  " + nome); }
  catch (e) { falhas++; console.log("FALHOU  " + nome + ": " + e.message); }
}
console.log("falhas: " + falhas);
process.exit(falhas ? 1 : 0);
