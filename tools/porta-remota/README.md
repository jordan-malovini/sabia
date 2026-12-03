# Porta de entrada: a página do Sabiá de fora de casa

Um segundo aparelho, um **ESP32-C3 Super Mini**, entra no Wi-Fi da casa e no
[Tailscale](https://tailscale.com). Quem abre o endereço dele pelo Tailscale é
repassado para a página do Sabiá. O resto da rede não fica acessível, e o
programa do Sabiá não muda. O C3 não é ligado aos relés.

Testado na bancada em 03/12/2026, com o celular no Wi-Fi da casa. **Falta testar
de fora da rede e por vários dias.**

## Compilar (ESP-IDF 5.3.2)

O cliente do Tailscale é o [TailTiny](https://github.com/Asimmimx/tailtiny), não
oficial, usado no commit `68351ae` (repositório `Asimmimx/microlink`):

    cd tools/porta-remota
    git clone https://github.com/Asimmimx/microlink tailtiny
    git -C tailtiny checkout 68351ae
    idf.py set-target esp32c3
    idf.py build
    cd build && python -m esptool --chip esp32c3 merge_bin -o ../sabia-porta-c3.bin @flash_args

Grave `sabia-porta-c3.bin` no endereço `0x0` (segure BOOT ao ligar o USB).

## Configurar

1. No Tailscale, em **Settings → Keys**, gere uma **auth key**.
2. Reserve no roteador um IP fixo para o Sabiá.
3. Entre na rede `SabiaPorta` (senha `sabia1234`) e abra `http://192.168.4.1`.
4. Preencha o Wi-Fi, a chave e o IP do Sabiá.
5. Em **Machines → sabia-porta**, marque **Disable key expiry**.
6. Com o Tailscale ligado no celular, abra `http://` e o endereço `100.x.y.z`.

Para apagar a configuração, segure BOOT por 3 s com o aparelho ligado.

## Alimentação

Pelos pinos `5V` e `GND`, não pelo 3,3 V. Não ligue o USB ao mesmo tempo.

## Cuidados

- A rede `SabiaPorta` só existe sem configuração, e a senha dela é pública.
- A chave fica gravada no C3 sem criptografia.
- O código da biblioteca não foi auditado por inteiro.
- `sabia.local` não funciona pelo Tailscale.
