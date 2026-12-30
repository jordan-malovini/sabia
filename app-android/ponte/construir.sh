#!/usr/bin/env bash
# Compila a ponte (o Tailscale de dentro do app) para o celular: PASTA/<tipo>/libsabiats.so.
# O Android só deixa um app rodar programas que vieram como "biblioteca" dentro do APK.
# 64 bits sai só com o Go; 32 bits (celulares mais simples) precisa do NDK do Android.
set -euo pipefail
PASTA=$(realpath -m "${1:?diga onde guardar}")
cd "$(dirname "$0")"

# Sem isto, o painel do Tailscale mostra uma versão estranha para o aparelho.
V=$(go list -m -f '{{.Version}}' tailscale.com)
CARIMBO="-X tailscale.com/version.longStamp=${V#v} -X tailscale.com/version.shortStamp=${V#v}"

compilar() {  # tipo do Android; o resto do ambiente vem de quem chama
  mkdir -p "$PASTA/$1"
  GOOS=android go build -trimpath -ldflags="-s -w $CARIMBO" -o "$PASTA/$1/libsabiats.so" .
}

CGO_ENABLED=0 GOARCH=arm64 compilar arm64-v8a

NDK=${ANDROID_NDK_HOME:-${ANDROID_NDK_LATEST_HOME:-}}
if [ -n "$NDK" ]; then
  CGO_ENABLED=1 GOARCH=arm GOARM=7 CC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi26-clang" \
    compilar armeabi-v7a
else
  echo "Sem o NDK do Android: o app só vai instalar em celular de 64 bits." >&2
fi
ls -l "$PASTA"/*/libsabiats.so
