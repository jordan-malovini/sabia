#!/usr/bin/env python3
"""SABIÁ - painel no computador a partir das planilhas do Drive.

Uso:
    python painel.py                          abre uma janela para escolher os arquivos
    python painel.py "SABIA 2026-S49.xlsx"    um ou vários arquivos .xlsx ou .csv

Gera painel_sabia.html ao lado do primeiro arquivo e abre no navegador.
Só usa a biblioteca padrão do Python. Os gráficos funcionam sem internet; a
previsão do tempo é buscada pelo navegador na Open-Meteo.
"""
import csv
import json
import re
import sys
import webbrowser
import zipfile
from pathlib import Path
from xml.etree import ElementTree

NS = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"
COLUNAS = ["dia", "tipo", "hora", "valor1", "valor2", "valor3", "valor4", "valor5", "valor6", "valor7"]


def ler_xlsx(caminho):
    with zipfile.ZipFile(caminho) as z:
        textos = []
        if "xl/sharedStrings.xml" in z.namelist():
            for si in ElementTree.fromstring(z.read("xl/sharedStrings.xml")).iter(NS + "si"):
                textos.append("".join(t.text or "" for t in si.iter(NS + "t")))
        aba = sorted(n for n in z.namelist() if re.match(r"xl/worksheets/sheet\d+\.xml$", n))[0]
        for linha in ElementTree.fromstring(z.read(aba)).iter(NS + "row"):
            celulas = [""] * len(COLUNAS)
            for c in linha.iter(NS + "c"):
                letras = re.match(r"[A-Z]+", c.get("r", "A")).group()
                i = 0
                for letra in letras:
                    i = i * 26 + ord(letra) - 64
                if i > len(COLUNAS):
                    continue
                if c.get("t") == "inlineStr":
                    valor = "".join(t.text or "" for t in c.iter(NS + "t"))
                else:
                    v = c.find(NS + "v")
                    valor = "" if v is None else v.text or ""
                    if c.get("t") == "s" and valor:
                        valor = textos[int(valor)]
                celulas[i - 1] = valor
            yield celulas


def ler_csv(caminho):
    texto = Path(caminho).read_text(encoding="utf-8-sig")
    separador = ";" if texto.split("\n", 1)[0].count(";") > 0 else ","
    for linha in csv.reader(texto.splitlines(), delimiter=separador):
        yield (linha + [""] * len(COLUNAS))[: len(COLUNAS)]


def numero(texto):
    try:
        return float(str(texto).replace(",", "."))
    except ValueError:
        return None


def carregar(caminhos):
    """Junta os arquivos. Um dia repetido vale o do último arquivo que o traz."""
    dias = {}
    for caminho in caminhos:
        leitor = ler_xlsx if str(caminho).lower().endswith(".xlsx") else ler_csv
        deste = {}
        for linha in leitor(caminho):
            if re.match(r"^\d{4}-\d{2}-\d{2}$", linha[0]):
                deste.setdefault(linha[0], []).append(linha)
        dias.update(deste)
    return dias


def resumir(dias):
    r = {"clima": [], "chuva": {}, "regasLista": [], "eventos": []}
    for dia in sorted(dias):
        r["chuva"][dia] = 0.0
        for linha in dias[dia]:
            tipo, hora, v = linha[1], linha[2], linha[3:]
            if tipo == "chuva":
                r["chuva"][dia] += numero(v[0]) or 0
            elif tipo == "clima":
                r["clima"].append((dia, hora, [numero(x) for x in v]))
            elif tipo == "rega":
                setor, segundos = numero(v[0]), numero(v[1])
                if setor is not None and segundos is not None:
                    r["regasLista"].append((dia, int(setor), segundos / 60))
            elif tipo == "evento":
                r["eventos"].append((dia, hora, v[0].lstrip("'")))
    r["clima"].sort(key=lambda c: (c[0], c[1]))
    r["eventos"].sort(key=lambda e: (e[0], e[1]))
    return r


def montar_html(r):
    """O HTML leva os dados junto; os gráficos são desenhados no navegador."""
    dados = {
        "dias": list(r["chuva"]),
        "chuva": r["chuva"],
        "clima": r["clima"],
        "regas": r["regasLista"],
        "eventos": r["eventos"],
    }
    # "<" escapado: o texto de um evento não pode fechar o <script>.
    texto = json.dumps(dados).replace("<", "\\u003c")
    return MODELO.replace("__DADOS__", texto)


MODELO = """<!doctype html><html lang=pt-BR><meta charset=utf-8><meta name=viewport content="width=device-width">
<title>Painel SABIÁ</title><style>
:root{--fundo:#F6F4EE;--cartao:#FFFFFF;--texto:#1B2A22;--suave:#55635B;--borda:#DDD8C9;--destaque:#2F6B4F;--chip:#E3EFE8;--agua:#2B6CA3;--calor:#B7791F}
body{margin:0;padding:24px;background:var(--fundo);color:var(--texto);font:15px system-ui,"Segoe UI",sans-serif}
main{max-width:1340px;margin:auto}h1{margin:0;color:var(--destaque)}h2{font-size:16px;margin:0 0 8px}
small,.suave{color:var(--suave);font-weight:400}
nav{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:16px}
button{font:inherit;color:var(--texto);background:var(--cartao);border:1px solid var(--borda);border-radius:10px;padding:8px 14px;cursor:pointer}
button.ativo{background:var(--destaque);border-color:var(--destaque);color:#fff}button:disabled{opacity:.4;cursor:default}
.cartoes,.graficos{display:grid;gap:14px;margin-top:14px}.cartoes{grid-template-columns:repeat(auto-fit,minmax(180px,1fr))}
.graficos{grid-template-columns:1fr}
section,.numero{background:var(--cartao);border:1px solid var(--borda);border-radius:12px;padding:16px}
.numero b{display:block;font-size:28px;margin-top:4px}
svg{width:100%;height:auto;display:block}svg text{fill:var(--suave);font-size:11px}
#previsao{margin-top:14px}#previsao form{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
input{font:inherit;color:var(--texto);border:1px solid var(--borda);border-radius:10px;padding:8px 12px;min-width:240px}
#dias{display:grid;grid-template-columns:repeat(auto-fit,minmax(120px,1fr));gap:8px;margin-top:10px}
#dias div{background:var(--chip);border-radius:10px;padding:10px}#dias b{display:block;font-size:20px}
.legenda{min-height:20px;margin:0 0 4px;color:var(--suave);font-size:13px}.legenda i{display:inline-block;width:12px;height:3px;margin:0 5px 3px 0}
table{width:100%;border-collapse:collapse}td,th{text-align:left;padding:5px 8px;border-bottom:1px solid var(--borda)}
</style><main><h1>SABIÁ</h1><div class=suave>Registro de irrigação e clima</div>
<nav id=periodos><button data-n=1>Dia</button><button data-n=7>Semana</button><button data-n=30>Mês</button><button data-n=0>Tudo</button>
<button id=antes title="Período anterior">‹</button><button id=depois title="Próximo período">›</button><span id=intervalo class=suave></span></nav>
<section id=previsao><h2>Previsão do tempo <small>próximos 7 dias · precisa de internet · fonte: <a href="https://open-meteo.com/">Open-Meteo</a></small></h2>
<form id=local><input id=cidade placeholder="Cidade, ou latitude, longitude"><button>Ver previsão</button><span id=onde class=suave></span></form><div id=dias></div></section>
<div class=cartoes id=cartoes></div><div class=graficos id=graficos></div>
<div class=graficos><section><h2>Eventos</h2><table id=eventos></table></section></div></main>
<script>
const D = __DADOS__;
const DIA = 864e5, ms = d => Date.parse(d + "T00:00:00Z");
const br = (v, c = 1) => v == null ? "–" : v.toFixed(c).replace(".", ",");
const curto = t => new Date(t).toISOString().slice(0, 10).split("-").reverse().slice(0, 2).join("/");
const comHora = t => curto(t) + " " + new Date(t).toISOString().slice(11, 13) + "h";
const validos = v => v.filter(x => x != null);
const media = v => validos(v).length ? validos(v).reduce((a, b) => a + b, 0) / validos(v).length : null;
const maior = v => validos(v).length ? Math.max(...validos(v)) : null;
const menor = v => validos(v).length ? Math.min(...validos(v)) : null;
const soma = v => validos(v).reduce((a, b) => a + b, 0);
const primeiro = ms(D.dias[0]), ultimo = ms(D.dias[D.dias.length - 1]);
let tamanho = 7, fim = ultimo;

function el(nome, attrs, pai) {
  const e = document.createElementNS("http://www.w3.org/2000/svg", nome);
  for (const k in attrs) e.setAttribute(k, attrs[k]);
  if (pai) pai.appendChild(e);
  return e;
}

// Curva monótona (Fritsch-Carlson): arredonda sem inventar picos entre os pontos.
function curva(p) {
  if (p.length < 2) return "";
  const n = p.length, d = [], m = [];
  for (let i = 0; i < n - 1; i++) { const dx = p[i+1][0] - p[i][0]; d.push(dx > 0 ? (p[i+1][1] - p[i][1]) / dx : 0); }
  m.push(d[0]);
  for (let i = 1; i < n - 1; i++) m.push(d[i-1] * d[i] <= 0 ? 0 : 2 / (1 / d[i-1] + 1 / d[i]));
  m.push(d[n-2]);
  let s = "M" + p[0][0] + "," + p[0][1];
  for (let i = 0; i < n - 1; i++) {
    const h = (p[i+1][0] - p[i][0]) / 3;
    s += "C" + (p[i][0] + h) + "," + (p[i][1] + m[i] * h) + " " + (p[i+1][0] - h) + "," + (p[i+1][1] - m[i+1] * h) + " " + p[i+1][0] + "," + p[i+1][1];
  }
  return s;
}

function grafico(titulo, unidade, tempos, series, op) {
  const s = document.createElement("section");
  s.innerHTML = "<h2>" + titulo + " <small>" + unidade + "</small></h2><p class=legenda></p>";
  document.getElementById("graficos").appendChild(s);
  const legenda = s.querySelector(".legenda");
  const fixa = series.length > 1 ? series.map(x => "<span><i style='background:var(" + x.cor + ")'></i>" + x.nome + "&nbsp;&nbsp;</span>").join("") : "";
  legenda.innerHTML = fixa;
  const todos = validos(series.flatMap(x => x.valores));
  if (!todos.length) { legenda.textContent = "Sem leituras neste período."; return; }
  const L = 1320, A = 230, E = 52, Dr = 12, T = 8, B = 26;
  let lo = op.barras ? 0 : Math.min(...todos), hi = Math.max(...todos);
  if (hi === lo) { hi += 1; if (!op.barras) lo -= 1; }
  const folga = (hi - lo) * 0.1;
  hi += folga; if (!op.barras) lo = Math.min(...todos) >= 0 ? Math.max(0, lo - folga) : lo - folga;
  const n = tempos.length, passo = (L - E - Dr) / n;
  const t0 = op.categorias ? 0 : tempos[0], t1 = op.categorias ? 0 : tempos[n-1];
  const x = i => op.categorias || op.barras || t1 === t0 ? E + passo * (i + .5) : E + 6 + (L - E - Dr - 12) * (tempos[i] - t0) / (t1 - t0);
  const y = v => T + (A - T - B) * (1 - (v - lo) / (hi - lo));
  const svg = el("svg", {viewBox: "0 0 " + L + " " + A, role: "img", "aria-label": titulo}, s);
  const casas = hi > 5000 ? 0 : 1;
  for (let k = 0; k < 5; k++) {
    const v = lo + (hi - lo) * k / 4;
    el("line", {x1: E, x2: L - Dr, y1: y(v), y2: y(v), stroke: "var(--borda)"}, svg);
    el("text", {x: E - 6, y: y(v) + 4, "text-anchor": "end"}, svg).textContent = br(v, casas);
  }
  const rotulo = i => op.categorias ? tempos[i] : op.hora ? comHora(tempos[i]) : curto(tempos[i]);
  const pulo = op.todos ? Math.max(1, Math.round(n / 24)) : Math.max(1, Math.ceil(n / 16));
  for (let i = 0; i < n; i += pulo) {
    if (op.hora && !op.todos) break;
    el("text", {x: Math.min(L - 18, Math.max(E + 14, x(i))), y: A - 8, "text-anchor": "middle"}, svg).textContent = op.hora && op.todos ? new Date(tempos[i]).toISOString().slice(11, 13) + "h" : rotulo(i);
  }
  // Na Semana, um rótulo no começo de cada dia.
  if (op.hora && !op.todos) tempos.forEach((q, i) => { if (i === 0 || Math.floor(q / DIA) !== Math.floor(tempos[i-1] / DIA)) el("text", {x: Math.max(E + 14, x(i)), y: A - 8, "text-anchor": "middle"}, svg).textContent = curto(q); });
  for (const serie of series) {
    const cor = "var(" + serie.cor + ")";
    if (op.barras) {
      const w = Math.min(36, Math.max(2, passo - 2));
      serie.valores.forEach((v, i) => { if (v) el("rect", {x: x(i) - w / 2, y: y(v), width: w, height: y(0) - y(v), rx: Math.min(3, w / 2), fill: cor}, svg); });
      continue;
    }
    // A linha só se interrompe quando faltam leituras por mais de um dia.
    let trecho = [], anterior = null;
    const desenhar = () => {
      if (trecho.length > 1) el("path", {d: curva(trecho), fill: "none", stroke: cor, "stroke-width": 2, "stroke-linecap": "round"}, svg);
      else if (trecho.length === 1) el("circle", {cx: trecho[0][0], cy: trecho[0][1], r: 3, fill: cor}, svg);
      trecho = [];
    };
    serie.valores.forEach((v, i) => {
      if (v == null || !Number.isFinite(v)) return;
      if (anterior != null && tempos[i] - anterior > DIA) desenhar();
      trecho.push([x(i), y(v)]); anterior = tempos[i];
    });
    desenhar();
  }
  const guia = el("line", {y1: T, y2: A - B, stroke: "var(--suave)", "stroke-dasharray": "3 3", visibility: "hidden"}, svg);
  svg.addEventListener("pointermove", ev => {
    const r = svg.getBoundingClientRect(), px = (ev.clientX - r.left) * L / r.width;
    let i = 0;
    for (let k = 1; k < n; k++) if (Math.abs(x(k) - px) < Math.abs(x(i) - px)) i = k;
    guia.setAttribute("x1", x(i)); guia.setAttribute("x2", x(i)); guia.setAttribute("visibility", "visible");
    legenda.textContent = rotulo(i) + ": " + series.map(q => (series.length > 1 ? q.nome + " " : "") + br(q.valores[i], casas) + " " + unidade).join(" · ");
  });
  svg.addEventListener("pointerleave", () => { guia.setAttribute("visibility", "hidden"); legenda.innerHTML = fixa; });
}

function desenhar() {
  const ini = tamanho ? fim - (tamanho - 1) * DIA : primeiro, ate = tamanho ? fim : ultimo;
  const dentro = d => ms(d) >= ini && ms(d) <= ate;
  const dias = D.dias.filter(dentro);
  const clima = D.clima.filter(c => dentro(c[0]));
  const regas = D.regas.filter(g => dentro(g[0]));
  const porHora = !!tamanho && tamanho <= 7;
  document.querySelectorAll("[data-n]").forEach(b => b.classList.toggle("ativo", +b.dataset.n === tamanho));
  document.getElementById("antes").disabled = !tamanho || ini <= primeiro;
  document.getElementById("depois").disabled = !tamanho || fim >= ultimo;
  const periodo = tamanho === 1 || Math.max(ini, primeiro) === ate ? curto(ate) : curto(Math.max(ini, primeiro)) + " a " + curto(ate);
  document.getElementById("intervalo").textContent = periodo + (porHora ? " · por hora" : " · resumo por dia");

  const col = i => clima.map(c => c[2][i]);
  const chuva = dias.map(d => D.chuva[d]);
  document.getElementById("cartoes").innerHTML = [
    ["Tempo regando", br(soma(regas.map(g => g[2]))) + " min"],
    ["Chuva", br(soma(chuva)) + " mm"],
    ["Temperatura", br(menor(col(1))) + " a " + br(maior(col(0))) + " °C"],
    ["Umidade média", br(media(col(2)), 0) + " %"],
  ].map(c => "<div class=numero><span class=suave>" + c[0] + "</span><b>" + c[1] + "</b></div>").join("");

  let tempos, v;
  // No Dia entram as 24 horas e no Mês todos os dias, mesmo os sem leitura.
  const diasDoPeriodo = [];
  for (let d = Math.max(ini, primeiro); d <= ate; d += DIA) diasDoPeriodo.push(d);
  const iso = d => new Date(d).toISOString().slice(0, 10);
  const minutos = h => { const p = String(h).split(":"); return parseInt(p[0], 10) * 60 + (parseInt(p[1], 10) || 0); };
  if (tamanho === 1) {
    let passo = 60;
    const mins = clima.map(c => minutos(c[1])).sort((a, b) => a - b);
    for (let k = 1; k < mins.length; k++) if (mins[k] > mins[k - 1]) passo = Math.min(passo, Math.max(10, mins[k] - mins[k - 1]));
    tempos = Array.from({length: Math.ceil(1440 / passo)}, (_, k) => ate + k * passo * 6e4);
    v = i => tempos.map((_, k) => { const c = clima.find(c => minutos(c[1]) === k * passo); return c ? c[2][i] : null; });
  } else if (porHora) {
    // Só entra leitura com hora que dá para ler, uma por horário (a última).
    // Uma hora estragada ou repetida virava NaN ou divisão por zero na curva
    // e apagava a linha dali em diante.
    const porTempo = new Map();
    clima.forEach(c => { const t = ms(c[0]) + minutos(c[1]) * 6e4; if (Number.isFinite(t)) porTempo.set(t, c); });
    tempos = [...porTempo.keys()].sort((a, b) => a - b);
    v = i => tempos.map(t => porTempo.get(t)[2][i]);
  } else {
    const comClima = tamanho === 30 ? diasDoPeriodo.map(iso) : dias.filter(d => clima.some(c => c[0] === d));
    tempos = comClima.map(ms);
    const juntar = [maior, menor, media, media, maior, media, maior];
    v = i => comClima.map(d => juntar[i](clima.filter(c => c[0] === d).map(c => c[2][i])));
  }
  document.getElementById("graficos").innerHTML = "";
  const mes = tamanho === 30, umDia = tamanho === 1;
  const op = {hora: porHora, todos: umDia || mes};
  grafico("Temperatura", "°C", tempos, [{nome: "Máxima", cor: "--calor", valores: v(0)}, {nome: "Mínima", cor: "--agua", valores: v(1)}], op);
  grafico("Umidade do ar" + (porHora ? "" : " (média do dia)"), "%", tempos, [{nome: "Umidade", cor: "--agua", valores: v(2)}], op);
  grafico("Pressão" + (porHora ? "" : " (média do dia)"), "hPa", tempos, [{nome: "Pressão", cor: "--destaque", valores: v(3)}], op);
  grafico("Luz" + (porHora ? "" : " (pico do dia)"), "lux", tempos, [{nome: "Luz", cor: "--calor", valores: v(4)}], op);
  grafico("Vento" + (porHora ? "" : " (média e maior rajada do dia)"), "m/s", tempos, [{nome: "Vento", cor: "--agua", valores: v(5)}, {nome: "Rajada", cor: "--calor", valores: v(6)}], op);
  const eixo = mes ? diasDoPeriodo.map(iso) : dias;
  const temposDia = eixo.map(ms), barras = {barras: true, todos: mes};
  grafico("Chuva por dia", "mm", temposDia, [{nome: "Chuva", cor: "--agua", valores: eixo.map(d => D.chuva[d] ?? null)}], barras);
  grafico("Rega por dia", "min", temposDia, [{nome: "Rega", cor: "--destaque", valores: eixo.map(d => soma(regas.filter(g => g[0] === d).map(g => g[2])))}], barras);
  const setores = [...new Set(regas.map(g => g[1]))].sort((a, b) => a - b);
  grafico("Rega por setor", "min", setores.map(n => "Setor " + n), [{nome: "Rega", cor: "--destaque", valores: setores.map(n => soma(regas.filter(g => g[1] === n).map(g => g[2])))}], {barras: true, categorias: true});

  const tabela = document.getElementById("eventos");
  tabela.innerHTML = "<tr><th>Dia</th><th>Hora</th><th>O que houve</th></tr>";
  D.eventos.filter(e => dentro(e[0])).reverse().forEach(e => {
    const linha = tabela.insertRow();
    [curto(ms(e[0])), e[1], e[2]].forEach(t => linha.insertCell().textContent = t);
  });
}

document.querySelectorAll("[data-n]").forEach(b => b.onclick = () => { tamanho = +b.dataset.n; fim = ultimo; desenhar(); });
document.getElementById("antes").onclick = () => { fim -= tamanho * DIA; desenhar(); };
document.getElementById("depois").onclick = () => { fim = Math.min(ultimo, fim + tamanho * DIA); desenhar(); };
desenhar();

// Previsão: é do dia de hoje em diante e não depende do período escolhido.
const CEU = c => c === 0 ? "Céu limpo" : c <= 2 ? "Poucas nuvens" : c === 3 ? "Nublado" : c <= 48 ? "Neblina"
  : c <= 57 ? "Garoa" : c <= 67 ? "Chuva" : c <= 77 ? "Neve" : c <= 82 ? "Pancadas de chuva" : c <= 86 ? "Neve" : "Trovoada";
const guardar = v => { try { localStorage.setItem("sabiaLocal", v); } catch (e) {} };
const lembrado = () => { try { return localStorage.getItem("sabiaLocal"); } catch (e) { return null; } };
async function pedir(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error("serviço");
  return r.json();
}
async function prever(texto) {
  const onde = document.getElementById("onde"), caixa = document.getElementById("dias");
  caixa.innerHTML = ""; onde.textContent = "Buscando...";
  try {
    let lat, lon, nome = texto;
    const par = texto.match(/^\\s*(-?\\d+(?:\\.\\d+)?)\\s*[,; ]\\s*(-?\\d+(?:\\.\\d+)?)\\s*$/);
    if (par) { lat = par[1]; lon = par[2]; }
    else {
      const g = await pedir("https://geocoding-api.open-meteo.com/v1/search?count=1&language=pt&name=" + encodeURIComponent(texto.trim()));
      if (!g.results) { onde.textContent = "Cidade não encontrada. Tente só o nome, ou latitude, longitude."; return; }
      const l = g.results[0];
      lat = l.latitude; lon = l.longitude; nome = [l.name, l.admin1, l.country].filter(Boolean).join(", ");
    }
    const p = await pedir("https://api.open-meteo.com/v1/forecast?latitude=" + lat + "&longitude=" + lon +
      "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_sum,precipitation_probability_max&timezone=auto&forecast_days=7");
    const q = p.daily;
    q.time.forEach((dia, i) => {
      const c = document.createElement("div");
      const semana = ["dom", "seg", "ter", "qua", "qui", "sex", "sáb"][new Date(ms(dia)).getUTCDay()];
      c.innerHTML = "<span class=suave>" + semana + " " + curto(ms(dia)) + "</span><br>" + CEU(q.weather_code[i]) +
        "<b>" + br(q.temperature_2m_max[i], 0) + "° / " + br(q.temperature_2m_min[i], 0) + "°</b>" +
        br(q.precipitation_sum[i]) + " mm · " + br(q.precipitation_probability_max[i], 0) + "% de chuva";
      caixa.appendChild(c);
    });
    onde.textContent = nome;
    guardar(texto);
  } catch (e) {
    onde.textContent = "Não consegui buscar a previsão. Confira a internet.";
  }
}
document.getElementById("local").onsubmit = ev => { ev.preventDefault(); const v = document.getElementById("cidade").value; if (v.trim()) prever(v); };
if (lembrado()) { document.getElementById("cidade").value = lembrado(); prever(lembrado()); }
</script></html>"""


def escolher_arquivos():
    from tkinter import Tk, filedialog

    janela = Tk()
    janela.withdraw()
    nomes = filedialog.askopenfilenames(title="Planilhas do SABIÁ", filetypes=[("Planilhas", "*.xlsx *.csv")])
    janela.destroy()
    return list(nomes)


def main():
    caminhos = sys.argv[1:] or escolher_arquivos()
    if not caminhos:
        return
    dias = carregar(caminhos)
    if not dias:
        sys.exit("Nenhuma linha do SABIÁ encontrada nesses arquivos.")
    saida = Path(caminhos[0]).resolve().parent / "painel_sabia.html"
    saida.write_text(montar_html(resumir(dias)), encoding="utf-8")
    print(f"Painel salvo em {saida}")
    webbrowser.open(saida.as_uri())


if __name__ == "__main__":
    main()
