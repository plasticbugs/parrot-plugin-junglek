The first release.

- Jungle King from your own MAME 0.288 set. Put `junglek.zip` in `/JUNGLEK` on the card and the plugin in `/PLUGINS/ARCADE`.
- The board runs on the cart with its sound and picture as MAME has them. One or two players take turns, with the console's controller or a USB pad on a powered hub.
- The stick moves, either fire button jumps, `*` or `#` puts in a coin, and 1 or 2 starts.
- The picture is squeezed from 224 lines to 192 and redrawn about 12 times a second, while the game and its sound run at full speed.

It's made with MAME 0.288's Taito SJ driver and chips (BSD 3-Clause), the Parrot Cart plugin template and SDK (MIT), TinyUSB (MIT) and the Raspberry Pi Pico SDK (BSD 3-Clause). The README and THIRD-PARTY.md have the full credits. The plugin has no ROMs in it.

Source: https://github.com/plasticbugs/parrot-plugin-junglek/tree/v0.1.1
