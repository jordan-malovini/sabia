#!/usr/bin/env bash
# Testa no computador a parte do app que não depende do Android.
set -euo pipefail
cd "$(dirname "$0")"
rm -rf build/teste
mkdir -p build/teste
javac -encoding UTF-8 -d build/teste src/io/github/jordanmalovini/sabia/Sabia.java \
  src/io/github/jordanmalovini/sabia/Tunel.java test/TesteSabia.java
java -Dstdout.encoding=UTF-8 -cp build/teste io.github.jordanmalovini.sabia.TesteSabia
