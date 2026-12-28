#!/usr/bin/env bash
# Monta o APK do app do Sabiá só com ferramentas do Ubuntu 24.04:
#   sudo apt-get install aapt apksigner zipalign dalvik-exchange android-sdk-platform-23 zip
# e um JDK (o "javac"). O resultado fica em app-android/build/sabia.apk.
set -euo pipefail
cd "$(dirname "$0")"

ANDROID_JAR=${ANDROID_JAR:-/usr/lib/android-sdk/platforms/android-23/android.jar}
VERSAO=${VERSAO:-1}

rm -rf build
mkdir -p build/classes

# Sem "lambdas" no código: o dalvik-exchange não sabe traduzi-las.
javac -encoding UTF-8 -source 8 -target 8 -Xlint:-options -bootclasspath "$ANDROID_JAR" \
  -d build/classes src/io/github/jordanmalovini/sabia/*.java
dalvik-exchange --dex --min-sdk-version=26 --output=build/classes.dex build/classes

aapt package -f -M AndroidManifest.xml -S res -I "$ANDROID_JAR" \
  --min-sdk-version 26 --target-sdk-version 34 --version-code "$VERSAO" --version-name "1.$VERSAO" \
  -F build/sem-assinar.apk
zip -q -j build/sem-assinar.apk build/classes.dex
zipalign -f 4 build/sem-assinar.apk build/alinhado.apk

# Sem chave própria (CHAVE e SENHA), cria uma nova: o app instala normalmente,
# mas para atualizar um app assinado com outra chave é preciso desinstalar antes.
SENHA=${SENHA:-sabia-temporaria}
if [ -z "${CHAVE:-}" ]; then
  CHAVE=build/chave.jks
  keytool -genkeypair -keystore "$CHAVE" -storepass "$SENHA" -keypass "$SENHA" -alias sabia \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Sabia" 2>/dev/null
fi
apksigner sign --ks "$CHAVE" --ks-pass "pass:$SENHA" --out build/sabia.apk build/alinhado.apk
apksigner verify build/sabia.apk
ls -l build/sabia.apk
