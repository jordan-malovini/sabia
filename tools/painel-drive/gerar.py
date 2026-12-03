#!/usr/bin/env python3
"""Gera o Painel.html do Apps Script a partir do modelo do painel.py, para não haver duas cópias à mão."""
import sys
from pathlib import Path

aqui = Path(__file__).resolve().parent
sys.path.insert(0, str(aqui.parent / "painel"))
sys.dont_write_bytecode = True
from painel import MODELO  # noqa: E402

html = MODELO.replace('<a href="https://open-meteo.com/">', '<a href="https://open-meteo.com/" target="_blank">')
(aqui / "Painel.html").write_text(html, encoding="utf-8")
