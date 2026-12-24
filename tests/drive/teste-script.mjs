// Testa o e-mail de alerta de tools/drive/Codigo.gs com os serviços do Google imitados.
// Rodar na raiz do repositório: node tests/drive/teste-script.mjs
import { readFileSync } from "node:fs";
import vm from "node:vm";
import assert from "node:assert/strict";

function novoAmbiente() {
  const guardado = new Map(), emails = [], gatilhos = [];
  const amb = {
    agora: Date.UTC(2026, 11, 24, 12, 0), emails, gatilhos, guardado, falharEmail: false,
  };
  const contexto = {
    console: { error() {} },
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
      getProjectTriggers: () => [...gatilhos],
      deleteTrigger: g => gatilhos.splice(gatilhos.indexOf(g), 1),
      newTrigger: nome => ({ timeBased: () => ({ everyHours: () => ({ create: () => gatilhos.push({ getHandlerFunction: () => nome }) }) }) }),
    },
  };
  vm.createContext(contexto);
  vm.runInContext(readFileSync(new URL("../../tools/drive/Codigo.gs", import.meta.url), "utf8"), contexto);
  amb.post = (parametros, corpo = "") => contexto.doPost({ parameter: parametros, postData: { contents: corpo } });
  amb.vigiar = () => contexto.vigiar();
  amb.instalar = () => contexto.instalarAlertas();
  amb.passar = horas => { amb.agora += horas * 3600000; };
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
