#!/usr/bin/env bash
# Monta o APK do app do Sabiá só com ferramentas do Ubuntu 24.04:
#   sudo apt-get install aapt apksigner zipalign dalvik-exchange android-sdk-platform-23 zip
# um JDK (o "javac") e o Go (para o Tailscale de dentro do app, ver ponte/construir.sh).
# O resultado fica em app-android/build/sabia.apk.
#
#   LIBS=pasta   usa a ponte já compilada (pasta/<tipo>/libsabiats.so), fora de build/.
#   TESTE=1      monta o "Sabiá teste", que se instala ao lado do app normal.
set -euo pipefail
cd "$(dirname "$0")"

ANDROID_JAR=${ANDROID_JAR:-/usr/lib/android-sdk/platforms/android-23/android.jar}
VERSAO=${VERSAO:-1}

rm -rf build
mkdir -p build/classes build/apk/lib

if [ -n "${LIBS:-}" ]; then
  cp -r "$LIBS"/. build/apk/lib/
else
  ponte/construir.sh build/apk/lib
fi

MANIFESTO=AndroidManifest.xml
SAIDA=build/sabia.apk
PACOTE=()
if [ "${TESTE:-}" = 1 ]; then
  MANIFESTO=build/AndroidManifest.xml
  SAIDA=build/sabia-teste.apk
  PACOTE=(--rename-manifest-package io.github.jordanmalovini.sabia.teste)
  sed 's/android:label="Sabiá"/android:label="Sabiá teste"/' AndroidManifest.xml > "$MANIFESTO"
fi

# Sem "lambdas" no código: o dalvik-exchange não sabe traduzi-las.
javac -encoding UTF-8 -source 8 -target 8 -Xlint:-options -bootclasspath "$ANDROID_JAR" \
  -d build/classes src/io/github/jordanmalovini/sabia/*.java
dalvik-exchange --dex --min-sdk-version=26 --output=build/classes.dex build/classes

aapt package -f -M "$MANIFESTO" -S res -I "$ANDROID_JAR" ${PACOTE[@]+"${PACOTE[@]}"} \
  --min-sdk-version 26 --target-sdk-version 34 --version-code "$VERSAO" --version-name "1.$VERSAO" \
  -F build/sem-assinar.apk
zip -q -j build/sem-assinar.apk build/classes.dex
(cd build/apk && zip -q -r ../sem-assinar.apk lib)
zipalign -f 4 build/sem-assinar.apk build/alinhado.apk

# Sem chave própria (CHAVE e SENHA), cria uma nova: o app instala normalmente,
# mas para atualizar um app assinado com outra chave é preciso desinstalar antes.
SENHA=${SENHA:-sabia-temporaria}
if [ -z "${CHAVE:-}" ]; then
  CHAVE=build/chave.jks
  keytool -genkeypair -keystore "$CHAVE" -storepass "$SENHA" -keypass "$SENHA" -alias sabia \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Sabia" 2>/dev/null
fi
apksigner sign --ks "$CHAVE" --ks-pass "pass:$SENHA" --out "$SAIDA" build/alinhado.apk
apksigner verify "$SAIDA"
ls -l "$SAIDA"
