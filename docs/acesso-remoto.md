# Acesso de longe

A própria página do Sabiá abre de fora de casa por um ESP32-C3 com Tailscale,
sem mudar o programa do controlador. Montagem, configuração e cuidados em
[tools/porta-remota](../tools/porta-remota/README.md).

Para não ter que ligar o Tailscale e abrir o endereço toda vez, use o
[app Android](../app-android/README.md): um toque e a página abre, em casa ou fora. O Tailscale vai dentro dele.

O Blynk foi testado e deixado de lado: a página do Sabiá faz tudo o que ele fazia,
e muito mais.
