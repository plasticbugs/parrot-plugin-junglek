# Jungle King: Taito's Jungle King (1982) on the ColecoVision, from your own MAME set.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/JUNGLEK.CVP
#
# and copy the .CVP into the card's /PLUGINS/ARCADE folder, and your MAME
# junglek.zip into /JUNGLEK (README.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(jungle_king C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-11-28).
set(BUILD_EPOCH 1795824000)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(jungle_king src/main.c src/jkcart.c src/jk.c src/jkvid.c src/jksnd.c)
# the board on the kit's libraries (lib/*/README.md)
target_sources(jungle_king PRIVATE
    ${PARROTCART_DIR}/lib/ay8910/ay8910.c
    ${PARROTCART_DIR}/lib/arcade/arclist.c ${PARROTCART_DIR}/lib/arcade/arcdac.c
    ${PARROTCART_DIR}/lib/arcade/arcscreen.c ${PARROTCART_DIR}/lib/arcade/arcroms.c
    ${PARROTCART_DIR}/lib/scalen/scalen.c ${PARROTCART_DIR}/lib/scalen/scfit.c
    ${PARROTCART_DIR}/lib/dips/dips.c ${PARROTCART_DIR}/lib/dips/dipscard.c
    ${PARROTCART_SDK}/sdk/swzip.c)
target_include_directories(jungle_king PRIVATE src)
# the board's file includes lib/z80 and lib/sched, built as the plugins build
# their emulation (lib/z80/README.md)
set_source_files_properties(src/jk.c PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
# Z80_COMPACT 1: the core 21 KB smaller for 2% more time (lib/z80/README.md,
# "A smaller core"), so it all fits in the cart's RAM
target_compile_definitions(jungle_king PRIVATE Z80_NO_TRACE Z80_COMPACT=1)
# The settings page (lib/dips) writes only into a junglek.dip that's there,
# which the menu makes from firmware 1.14 (USES dips below): the plugin has
# too little RAM left for the file system's fs_create() and the writing it
# brings (lib/dips/dipscard.h: 14 to 20 KB in the plugins measured)
target_compile_definitions(jungle_king PRIVATE DIPS_NO_CREATE)
parrotcart_frames(jungle_king BACK_TO_BACK)   # lists with samples, back to back (lib/arcade)

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(jungle_king PADS CARD)
# The USB code at -Os: with the USB pad fix (TinyUSB's RP2 host driver polls
# every interrupt endpoint in software, and the Xbox pads) the plugin no
# longer fit below the launch block at -O3. Only core 0 runs it.
file(GLOB_RECURSE usb_os ${PICO_TINYUSB_PATH}/src/*.c)
foreach(f cvpad.c swpro.c hidpad.c xinput.c cvusb.c)
    list(APPEND usb_os ${PARROTCART_SDK}/sdk/${f})
endforeach()
set_property(SOURCE ${usb_os} APPEND PROPERTY COMPILE_OPTIONS -Os)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(jungle_king ID parrotcart.junglek NAME "Jungle King" VERSION 0.1.6 BY "Parrot Cart"
              ICON src/icon.txt README README.md FILE JUNGLEK.CVP
              NEEDS /ARCADE/junglek.zip USES dips)
