// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jkroms.h -- Jungle King's ROMs as MAME 0.288's junglek set has them
// (taitosj.cpp's ROM_START( junglek )): name, size, CRC-32, and where each
// goes in the board's arrays (jk.h). The cart and the Mac tests share it.
#ifndef JKROMS_H
#define JKROMS_H

#include <stdint.h>

enum { JK_R_MAIN, JK_R_SOUND, JK_R_GFX, JK_R_PROM };

typedef struct {
    const char *name;
    uint32_t size, crc;
    uint8_t region;
    uint32_t at;                        // in the region's array
} jk_romdef_t;

#define JK_NROMS 21
static const jk_romdef_t jk_roms[JK_NROMS] = {
    {"kn21-1.bin", 0x1000, 0x45f55d30, JK_R_MAIN, 0x0000},
    {"kn22-1.bin", 0x1000, 0x07cc9a21, JK_R_MAIN, 0x1000},
    {"kn43.bin", 0x1000, 0xa20e5a48, JK_R_MAIN, 0x2000},
    {"kn24.bin", 0x1000, 0x19ea7f83, JK_R_MAIN, 0x3000},
    {"kn25.bin", 0x1000, 0x844365ea, JK_R_MAIN, 0x4000},
    {"kn46.bin", 0x1000, 0x27a95fd5, JK_R_MAIN, 0x5000},
    {"kn47.bin", 0x1000, 0x5c3199e0, JK_R_MAIN, 0x6000},
    {"kn28.bin", 0x1000, 0x194a2d09, JK_R_MAIN, 0x7000},
    {"kn60.bin", 0x1000, 0x1a9c0a26, JK_R_MAIN, 0x8000},   // MAME's 0x11000: the bank's top half
    {"kn37.bin", 0x1000, 0xdee7f5d4, JK_R_SOUND, 0x0000},
    {"kn38.bin", 0x1000, 0xbffd3d21, JK_R_SOUND, 0x1000},
    {"kn59-1.bin", 0x1000, 0xcee485fc, JK_R_SOUND, 0x2000},
    {"kn29.bin", 0x1000, 0x8f83c290, JK_R_GFX, 0x0000},
    {"kn30.bin", 0x1000, 0x89fd19f1, JK_R_GFX, 0x1000},
    {"kn51.bin", 0x1000, 0x70e8fc12, JK_R_GFX, 0x2000},
    {"kn52.bin", 0x1000, 0xbcbac1a3, JK_R_GFX, 0x3000},
    {"kn53.bin", 0x1000, 0xb946c87d, JK_R_GFX, 0x4000},
    {"kn34.bin", 0x1000, 0x320db2e1, JK_R_GFX, 0x5000},
    {"kn55.bin", 0x1000, 0x70aef58f, JK_R_GFX, 0x6000},
    {"kn56.bin", 0x1000, 0x932eb667, JK_R_GFX, 0x7000},
    {"eb16.22", 0x0100, 0xb833b5ea, JK_R_PROM, 0x0000},
};

#endif
