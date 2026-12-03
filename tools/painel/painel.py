#!/usr/bin/env python3
"""SABIÁ - painel no computador a partir das planilhas do Drive.

Uso:
    python painel.py                          abre uma janela para escolher os arquivos
    python painel.py "SABIA 2026-S49.xlsx"    um ou vários arquivos .xlsx ou .csv

Gera painel_sabia.html ao lado do primeiro arquivo e abre no navegador.
Só usa a biblioteca padrão do Python e funciona sem internet.
"""
import csv
import html
import re
import sys
import webbrowser
import zipfile
from datetime import date
from pathlib import Path
from xml.etree import ElementTree

NS = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"
COLUNAS = ["dia", "tipo", "hora", "valor1", "valor2", "valor3", "valor4", "valor5"]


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
    r = {"clima": [], "chuva": {}, "regas": {}, "regaDia": {}, "eventos": []}
    for dia in sorted(dias):
        r["chuva"][dia] = 0.0
        r["regaDia"][dia] = 0.0
        for linha in dias[dia]:
            tipo, hora, v = linha[1], linha[2], linha[3:]
            if tipo == "chuva":
                r["chuva"][dia] += numero(v[0]) or 0
            elif tipo == "clima":
                r["clima"].append((dia, hora, [numero(x) for x in v]))
            elif tipo == "rega":
                setor, segundos = numero(v[0]), numero(v[1])
                if setor is not None and segundos is not None:
                    r["regas"][int(setor)] = r["regas"].get(int(setor), 0) + segundos / 60
                    r["regaDia"][dia] += segundos / 60
            elif tipo == "evento":
                r["eventos"].append((dia, hora, v[0].lstrip("'")))
    r["clima"].sort(key=lambda c: (c[0], c[1]))
    r["eventos"].sort(key=lambda e: (e[0], e[1]))
    return r


def br(valor, casas=1):
    return "–" if valor is None else f"{valor:.{casas}f}".replace(".", ",")


def curto(dia):
    return date.fromisoformat(dia).strftime("%d/%m")


def escala(valores, do_zero):
    menor, maior = (0 if do_zero else min(valores)), max(valores)
    if maior == menor:
        maior, menor = maior + 1, menor if do_zero else menor - 1
    folga = (maior - menor) * 0.1
    return (0 if do_zero else menor - folga), maior + folga


def grafico(titulo, rotulos, series, unidade, barras=False):
    """series: lista de (nome, classe, valores). Devolve um cartão com SVG."""
    todos = [v for _, _, vs in series for v in vs if v is not None]
    cabeca = f"<section><h2>{titulo} <small>{unidade}</small></h2>"
    if not todos:
        return cabeca + "<p class=vazio>Sem leituras.</p></section>"
    L, A, E, D, T, B = 640, 230, 48, 12, 10, 28
    menor, maior = escala(todos, barras)
    n = len(rotulos)
    passo = (L - E - D) / n

    def x(i):
        return E + passo * (i + 0.5)

    def y(v):
        return T + (A - T - B) * (1 - (v - menor) / (maior - menor))

    s = [f'<svg viewBox="0 0 {L} {A}" role="img" aria-label="{titulo}">']
    for k in range(5):
        v = menor + (maior - menor) * k / 4
        s.append(f'<line class=grade x1={E} x2={L - D} y1={y(v):.1f} y2={y(v):.1f} />')
        s.append(f'<text x={E - 6} y={y(v) + 4:.1f} text-anchor=end>{br(v)}</text>')
    pulo = max(1, -(-n // 8))
    for i in range(0, n, pulo):
        s.append(f'<text x={x(i):.1f} y={A - 8} text-anchor=middle>{rotulos[i]}</text>')
    for nome, classe, valores in series:
        if barras:
            largura = min(36, max(2, passo - 2))
            for i, v in enumerate(valores):
                if v:
                    s.append(f'<rect class="{classe}" x={x(i) - largura / 2:.1f} y={y(v):.1f} width={largura:.1f} '
                             f'height={y(0) - y(v):.1f} rx=3><title>{rotulos[i]}: {br(v)} {unidade}</title></rect>')
            continue
        trecho = []
        for i, v in enumerate(valores + [None]):
            if v is None:
                if len(trecho) > 1:
                    s.append(f'<polyline class="{classe}" points="{" ".join(trecho)}" />')
                trecho = []
            else:
                trecho.append(f"{x(i):.1f},{y(v):.1f}")
        for i, v in enumerate(valores):
            if v is not None:
                s.append(f'<circle class="{classe}" cx={x(i):.1f} cy={y(v):.1f} r=4>'
                         f'<title>{rotulos[i]} · {nome}: {br(v)} {unidade}</title></circle>')
    s.append("</svg>")
    legenda = ""
    if len(series) > 1:
        legenda = "<p class=legenda>" + "".join(f'<span><i class="{c}"></i>{n_}</span>' for n_, c, _ in series) + "</p>"
    return cabeca + legenda + "".join(s) + "</section>"


ESTILO = """
:root{color-scheme:light dark;--fundo:#f4f4f1;--cartao:#fcfcfb;--texto:#0b0b0b;--fraco:#666560;--linha:#e4e3df;--s1:#2a78d6;--s2:#eb6834}
@media (prefers-color-scheme:dark){:root{--fundo:#111110;--cartao:#1a1a19;--texto:#fff;--fraco:#a5a49c;--linha:#33332f;--s1:#3987e5;--s2:#d95926}}
body{margin:0;padding:24px;background:var(--fundo);color:var(--texto);font:15px system-ui,Segoe UI,sans-serif}
main{max-width:1340px;margin:auto}h1{margin:0}h2{font-size:16px;margin:0 0 8px}small,.sub,.vazio{color:var(--fraco);font-weight:400}
.cartoes,.graficos{display:grid;gap:14px;margin-top:18px}.cartoes{grid-template-columns:repeat(auto-fit,minmax(180px,1fr))}
.graficos{grid-template-columns:repeat(auto-fit,minmax(min(100%,480px),1fr))}
section,.numero{background:var(--cartao);border:1px solid var(--linha);border-radius:12px;padding:16px}
.numero b{display:block;font-size:30px;margin-top:4px}.numero span{color:var(--fraco)}
svg{width:100%;height:auto}svg text{fill:var(--fraco);font-size:11px}.grade{stroke:var(--linha)}
polyline{fill:none;stroke-width:2}polyline.a{stroke:var(--s1)}polyline.b{stroke:var(--s2)}
circle.a,rect.a{fill:var(--s1)}circle.b{fill:var(--s2)}.legenda{margin:0 0 6px;color:var(--fraco)}
.legenda span{margin-right:14px}.legenda i{display:inline-block;width:10px;height:10px;border-radius:2px;margin-right:5px}
i.a{background:var(--s1)}i.b{background:var(--s2)}
table{width:100%;border-collapse:collapse}td,th{text-align:left;padding:5px 8px;border-bottom:1px solid var(--linha)}
"""


def montar_html(r):
    dias = list(r["chuva"])
    horas = [f"{curto(d)} {h[:2]}h" for d, h, _ in r["clima"]]
    col = lambda i: [v[i] for _, _, v in r["clima"]]
    maximas = [v for v in col(0) if v is not None]
    minimas = [v for v in col(1) if v is not None]
    umidades = [v for v in col(2) if v is not None]
    setores = sorted(r["regas"])
    numeros = [
        ("Período", curto(dias[0]) if len(dias) == 1 else f"{curto(dias[0])} a {curto(dias[-1])}"),
        ("Tempo regando", f"{br(sum(r['regas'].values()))} min"),
        ("Chuva", f"{br(sum(r['chuva'].values()))} mm"),
        ("Temperatura", f"{br(min(minimas))} a {br(max(maximas))} °C" if maximas and minimas else "–"),
        ("Umidade média", f"{br(sum(umidades) / len(umidades), 0)} %" if umidades else "–"),
    ]
    graficos = [
        grafico("Temperatura por hora", horas, [("Máxima", "b", col(0)), ("Mínima", "a", col(1))], "°C"),
        grafico("Umidade do ar", horas, [("Umidade", "a", col(2))], "%"),
        grafico("Pressão", horas, [("Pressão", "a", col(3))], "hPa"),
        grafico("Luz", horas, [("Luz", "a", col(4))], "lux"),
        grafico("Rega por setor", [f"Setor {s}" for s in setores], [("Rega", "a", [r["regas"][s] for s in setores])], "min", True),
        grafico("Rega por dia", [curto(d) for d in dias], [("Rega", "a", [r["regaDia"][d] for d in dias])], "min", True),
        grafico("Chuva por dia", [curto(d) for d in dias], [("Chuva", "a", [r["chuva"][d] for d in dias])], "mm", True),
    ]
    linhas = "".join(f"<tr><td>{curto(d)}</td><td>{html.escape(h)}</td><td>{html.escape(t)}</td></tr>"
                     for d, h, t in reversed(r["eventos"]))
    cartoes = "".join(f"<div class=numero><span>{n}</span><b>{v}</b></div>" for n, v in numeros)
    return (f"<!doctype html><html lang=pt-BR><meta charset=utf-8><meta name=viewport content='width=device-width'>"
            f"<title>Painel SABIÁ</title><style>{ESTILO}</style><main><h1>SABIÁ</h1>"
            f"<div class=sub>Registro de irrigação e clima. Passe o mouse nos pontos para ver os valores.</div>"
            f"<div class=cartoes>{cartoes}</div><div class=graficos>{''.join(graficos)}</div>"
            f"<div class=graficos><section><h2>Eventos</h2><table><tr><th>Dia</th><th>Hora</th><th>O que houve</th></tr>"
            f"{linhas}</table></section></div></main></html>")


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
