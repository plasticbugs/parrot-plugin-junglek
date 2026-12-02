# Jungle King

Taito's Jungle King (1982) on the ColecoVision. The arcade board runs on the cart from your own MAME set, with its sound and picture as MAME has them.

## Controls

- Stick: run, swim and duck
- Either fire button: jump, or stab while swimming
- Keypad \* or #: put in a coin
- Keypad 1: one player. 2: two players, taking turns on the same controller
- A USB pad: the d-pad or left stick moves, any face button jumps, - puts in a coin and + starts
- Keypad 3 (or a USB pad's Home button): the game's settings, its DIP switches. The stick picks one and changes it, fire or 3 goes back, and 0 puts back the factory's settings. A change starts the game again, and the high score starts over.
- RESET, or both fire buttons and \* held for 2 seconds (Select and Start on a USB pad): back to the cart's menu

## What it needs

- Copy `JUNGLEK.CVP` to `/PLUGINS/ARCADE` on the card.
- Your MAME set "junglek" (MAME 0.288's set, 21 files) can go anywhere on the card, as `junglek.zip` or as its loose files. The cart looks for `/ARCADE/junglek.zip` first. If it isn't there, the cart asks you to pick it the first time and remembers where it is. For loose files, pick any one of them. The plugin checks each one and names the first that's missing or wrong. Cart firmware older than 1.11 looks only in `/ARCADE` and `/JUNGLEK`.
- The settings are kept in `junglek.dip` next to the set. Cart firmware 1.14 or later makes that file. With older firmware a change lasts until the cart is switched off, and the settings page says so.
- For a USB pad, you need a powered USB hub between it and the cart, because the cart can't power it.

Until you change them, the settings are MAME's: 3 lives, 1 coin for 1 credit, no extra lives and no finish bonus.

## The picture

The arcade's picture is 256 by 224 and the console's is 256 by 192. The score lines at the top and the credit line at the bottom stay full size, and the lines between are squeezed into the rest, about one pair of lines in six made into one. The colours are the nearest of the console's 15. The board runs at full speed with all its sound, and the picture is redrawn a band at a time in the time that's left, about 12 times a second (6 to 20).

After RESET, the menu shows the plugin's note, like `JK 12/s 0 late 14.2ms`: pictures in the last second, lists the console had to play twice since the game started, and the longest a list took to make in the last second.

## Credits

- MAME 0.288's Taito SJ driver (`taitosj.cpp`, `taitosj_m.cpp`, `taitosj_v.cpp`), by Nicola Salmoria, BSD 3-Clause: <https://github.com/mamedev/mame>
- MAME 0.288's Z80, by Juergen Buchmueller and Andrei I. Holub, BSD 3-Clause, as the kit's lib/z80: <https://github.com/mamedev/mame>
- MAME 0.288's AY-3-8910, by Couriersud, BSD 3-Clause, as the kit's lib/ay8910: <https://github.com/mamedev/mame>
- MAME 0.288's scheduler, by Aaron Giles, BSD 3-Clause, as the kit's lib/sched: <https://github.com/mamedev/mame>
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- OGX-Mini's Xbox pad drivers, by wiredOpposite, OpenStickCommunity, Jason Skuby and Ryan Wendland, MIT: <https://github.com/wiredopposite/OGX-Mini>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

Jungle King is a trademark of its owner. This plugin isn't made or approved by them. It has none of the game's ROMs and reads yours from the card.

Source: <https://github.com/plasticbugs/parrot-plugin-junglek>

## License

BSD-3-Clause. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects.

## Building

```sh
cmake -B build -G Ninja \
  -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

That makes `build/JUNGLEK.CVP`.

## Testing

The tests need your `junglek.zip` and never copy it into the repository.

- `test/jk/compare.sh`: the board against MAME 0.288 frame by frame: RAM, registers, pictures, every AY write and the sound. It needs `mame`, and `MAME_SRC` set to MAME's source at the same version.
- `JK_ROMS=junglek.zip test/run.sh junglek junglek-usb junglek-noroms`: the plugin on the kit's model of the console, played from the keypad and from a USB pad, then replayed through the real kernel in MAME. `MAME_ROMPATH` is a folder with the ColecoVision BIOS.
- `JUNGLEK_ZIP=junglek.zip test/run.sh junglek-need junglek-wrong`: the set where the menu found it, in a folder of its own, and a zip that isn't Jungle King's set. `junglek-wrong` needs no ROMs.
- `JK_DSW="2f 01 fe" test/jk/compare.sh 3600 test/jk/game.script`: the same with the DIP switches set (DSW1, DSW2 and DSW3 in hex, here 5 lives, 1 coin for 2 credits and an extra life at 10000), MAME given them through a cfg file.
- `JUNGLEK_ZIP=junglek.zip test/run.sh junglek-dips`: the settings page on the console's model. 5 lives set and kept in the `junglek.dip` the menu makes, the game started again with them, the same card again with the page left shut, a card whose page was never opened, a card with no file, where the page says the change isn't saved, and the page closed with fire in a game without the player jumping.
- `test/bench.c`: each list's time on the cart's CPU with `tools/armcount`. The top of the file says how to run it.

`docs/testing.md` covers the model of the console, and `docs/simulator.md` covers playing it on the Mac with `sim/run.sh src`.
