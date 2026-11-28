# SABIÁ - imagem completa da memória flash (bootloader + partições + programa).
#
# Roda depois de cada compilação (extra_scripts no platformio.ini) e junta
# tudo num arquivo só, nos endereços certos, para gravar a partir do 0x0:
#   esp32s3        -> .pio/build/esp32s3/sabia-wokwi.bin (simulador Wokwi)
#   esp32s3-n16r8  -> .pio/build/esp32s3-n16r8/sabia-n16r8-completo.bin
#                     (placa real, gravável pelo navegador; ver README)
#
# Por quê: com só o firmware.bin, o Wokwi usa uma tabela de partições
# própria, com 1,25 MB para o programa. O SABIÁ passou desse tamanho, e o ESP
# simulado reiniciava sem parar logo no boot. Com a imagem completa, vale a
# tabela de partições do projeto. No simulador ela é a "huge_app", de 4 MB,
# que é o tamanho da flash do ESP32-S3 do Wokwi (ver platformio.ini).

Import("env")  # noqa: F821 (fornecido pelo PlatformIO)

programa = "$BUILD_DIR/${PROGNAME}.bin"
imagem = ("$BUILD_DIR/sabia-wokwi.bin" if env["PIOENV"] == "esp32s3"  # noqa: F821
          else "$BUILD_DIR/sabia-n16r8-completo.bin")
placa = env.BoardConfig()  # noqa: F821


def esptool(env):
    # Nas versões antigas da plataforma o esptool é um script Python; nas
    # novas, um executável. Os dois aceitam os mesmos argumentos.
    caminho = env.subst("$OBJCOPY")
    return ["$PYTHONEXE", "$OBJCOPY"] if caminho.endswith(".py") else ["$OBJCOPY"]


def juntar(source, target, env):
    partes = env.Flatten(env.get("FLASH_EXTRA_IMAGES", [])) + ["$ESP32_APP_OFFSET", programa]
    comando = esptool(env) + ["--chip", placa.get("build.mcu", "esp32s3"), "merge_bin",
               "--flash_mode", "dio", "--flash_size", placa.get("upload.flash_size", "8MB"), "-o", imagem] + partes
    env.Execute(" ".join('"%s"' % p if " " in env.subst(p) else p for p in comando))


env.AddPostAction(programa, juntar)  # noqa: F821
