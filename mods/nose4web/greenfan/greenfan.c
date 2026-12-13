/* NOSE4Web N80 (nose4webgreenfan): two IceRinkHor map cells beside the stairs show other fans'
 * tiles; the ROM mod patches the map. Here the native game patches plane B after dobitmap when
 * the ROM still has the cartridge values (port-only or stock ROM). */
#include "game.h"
#include "greenfan.h"
#include "hal.h"
#include "rules.h"
#include "rom.h"

enum { GREENFAN_X0 = 16, GREENFAN_Y0 = 104, GREENFAN_X1 = 24, GREENFAN_Y1 = 120 };

int greenfan_rect_hits(int16_t sx, int16_t sy, int wpx, int hpx)
{
    if (!FIX(FIX_GREENFAN)) return 0;
    return sx < GREENFAN_X1 && sx + wpx > GREENFAN_X0 && sy < GREENFAN_Y1 && sy + hpx > GREENFAN_Y0;
}

void greenfan_patch_hor_rink(uint32_t map)
{
    if (!FIX(FIX_GREENFAN)) return;
    static const struct { uint16_t col, row, was, now; } cells[] = {
        { 2, 13, 0x0063, 0x206A },
        { 2, 14, 0x006E, 0x2074 },
    };
    uint16_t w = m16(map);
    uint16_t attr = g.printa & 0xF800u;
    uint16_t start = g.rinkvrcset;
    uint16_t px = g.printx, py = g.printy;
    for (size_t i = 0; i < sizeof cells / sizeof cells[0]; i++) {
        uint16_t off = (uint16_t)((cells[i].row * w + cells[i].col) << 1);
        if (m16(map + 4 + (int16_t)off) != cells[i].was) continue;
        g.printx = cells[i].col;
        g.printy = cells[i].row;
        xyVmMap();
        vdp_data((uint16_t)(cells[i].now + start) ^ attr);
    }
    g.printx = px;
    g.printy = py;
}