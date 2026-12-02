// junglek_dips.h -- made by tools/mkdips.py from MAME 0.288's junglek (Jungle King (Japan)); don't edit.
// Its ports: 0 DSW1, 1 DSW3, 2 DSW2.
// Command: tools/mkdips.py junglek --title 'JUNGLE KING' --hide 'Year Display' --hide 'Infinite Lives' --hide 'Coin Slots' -o src/junglek_dips.h
#pragma once
#include "dips/dips.h"

static const dips_switch_t junglek_dips_sw[] = {
    {"FINISH", 0, 0x03, 0, 4},   // DSW1 Finish Bonus
    {"LIVES", 0, 0x18, 4, 4},   // DSW1 Lives
    {"BONUS LIFE", 1, 0x03, 8, 4},   // DSW3 Bonus Life
    {"COIN A", 2, 0x0f, 12, 16},   // DSW2 Coin A
};

static const dips_option_t junglek_dips_opt[] = {
    {0x03, DIPS_ALWAYS, 0, 0, "NONE"},
    {0x02, DIPS_ALWAYS, 0, 0, "TIMER X1"},
    {0x01, DIPS_ALWAYS, 0, 0, "TIMER X2"},
    {0x00, DIPS_ALWAYS, 0, 0, "TIMER X3"},
    {0x18, DIPS_ALWAYS, 0, 0, "3"},
    {0x10, DIPS_ALWAYS, 0, 0, "4"},
    {0x08, DIPS_ALWAYS, 0, 0, "5"},
    {0x00, DIPS_ALWAYS, 0, 0, "6"},
    {0x02, DIPS_ALWAYS, 0, 0, "10000"},
    {0x01, DIPS_ALWAYS, 0, 0, "20000"},
    {0x00, DIPS_ALWAYS, 0, 0, "30000"},
    {0x03, DIPS_ALWAYS, 0, 0, "NONE"},
    {0x0f, DIPS_ALWAYS, 0, 0, "9 COINS/1 CREDIT"},
    {0x0e, DIPS_ALWAYS, 0, 0, "8 COINS/1 CREDIT"},
    {0x0d, DIPS_ALWAYS, 0, 0, "7 COINS/1 CREDIT"},
    {0x0c, DIPS_ALWAYS, 0, 0, "6 COINS/1 CREDIT"},
    {0x0b, DIPS_ALWAYS, 0, 0, "5 COINS/1 CREDIT"},
    {0x0a, DIPS_ALWAYS, 0, 0, "4 COINS/1 CREDIT"},
    {0x09, DIPS_ALWAYS, 0, 0, "3 COINS/1 CREDIT"},
    {0x08, DIPS_ALWAYS, 0, 0, "2 COINS/1 CREDIT"},
    {0x00, DIPS_ALWAYS, 0, 0, "1 COIN/1 CREDIT"},
    {0x01, DIPS_ALWAYS, 0, 0, "1 COIN/2 CREDITS"},
    {0x02, DIPS_ALWAYS, 0, 0, "1 COIN/3 CREDITS"},
    {0x03, DIPS_ALWAYS, 0, 0, "1 COIN/4 CREDITS"},
    {0x04, DIPS_ALWAYS, 0, 0, "1 COIN/5 CREDITS"},
    {0x05, DIPS_ALWAYS, 0, 0, "1 COIN/6 CREDITS"},
    {0x06, DIPS_ALWAYS, 0, 0, "1 COIN/7 CREDITS"},
    {0x07, DIPS_ALWAYS, 0, 0, "1 COIN/8 CREDITS"},
};

static const dips_game_t junglek_dips = {
    "JUNGLE KING", "junglek", 3, 4, 0,
    {0x3f, 0xff, 0x00},
    {0x1b, 0x03, 0x0f},
    junglek_dips_sw, junglek_dips_opt,
};
