/* The calendar's art for a roster set's season (mods/season/season_teams.c season_subst): the opponents' abbreviations
 * (CalOpponentMap: a row of 3 tiles a team) and the month names (CalMonthMap: 2 rows of 10 tiles a month). The season's
 * own are NHL 95's, read off the player's NHL 95 ROM (mods/season/season_pics.c): 26 teams of 1994-95 and October through
 * April. Here they are drawn again in the same letters, for the roster set's teams and September through June: each
 * letter is read off the art itself, where a name shows it on its own (its columns of letter pixels between empty
 * ones); the few that no name shows (K Q X Z; S of the month names) are drawn here in the same style. */
#include <stdint.h>
#include <string.h>
#include "season.h"

enum { OPP, MON };
static const struct font {
    unsigned w, rows, x0;      /* a frame's width and height in pixels; the letters' first column (0: centred) */
    const char *names;          /* the source frames' text, in order, space apart */
} F[2] = {
    { 24, 8, 2, "ANH BOS BUF CGY CHI DAL DET EDM FLA HFD LA MTL NJ NYI NYR OTW PHI PIT QUE SJ STL TB TOR VAN WAS WPG" },
    { 80, 16, 0, "OCTOBER NOVEMBER DECEMBER JANUARY FEBRUARY MARCH APRIL" },
};
/* the letters no source name shows: rows of the cell from its top row (5 the letter, 2 its edge, 1 its shadow) */
static const char *const drawn[2][4][2] = {
    { { "K", "5..5\0" "5.51\0" "551.\0" "5.5.\0" "5115\0" ".1.1" },
      { "Q", ".55.\0" "5115\0" "51.5\0" "5.51\0" ".5155\0" "..1.1" },
      { "X", "5..5\0" "5..51\0" ".551\0" "5115\0" "51.51\0" ".1..1" },
      { "Z", "5555\0" ".1151\0" "..551\0" ".5511\0" "55555\0" ".1111" } },
    { { "S", ".555552\0" "5521111\0" "552....\0" "1555552\0" ".111552\0" "....552\0" "5555521\0" "111111." },
      { 0, 0 }, { 0, 0 }, { 0, 0 } },
};

struct glyph { unsigned w; uint8_t px[16][12]; };
static struct glyph G[2][128];
static int have[2][128];

static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)rd16(p) << 16 | rd16(p + 2); }
static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v & 0xFFFF); }

/* a .map.jim's pixels (one 4-bit colour a byte), w x h tiles; 0 if it is not one */
static int decode(const uint8_t *s, uint32_t n, uint8_t *px, unsigned maxw, unsigned maxh, unsigned *W, unsigned *H)
{
    if (n < 14) return 0;
    uint32_t mo = rd32(s + 4);
    unsigned count = rd16(s + 8);
    if (10 + 32u * count > n || mo + 4 > n) return 0;
    unsigned w = rd16(s + mo), h = rd16(s + mo + 2);
    if (w * 8 > maxw || h * 8 > maxh || mo + 4 + 2u * w * h > n) return 0;
    memset(px, 0, (size_t)maxw * maxh);
    for (unsigned i = 0; i < w * h; i++) {
        unsigned wd = rd16(s + mo + 4 + 2 * i), t = wd & 0x7FF;
        if (t >= count) continue;
        const uint8_t *tb = s + 10 + 32 * t;
        for (unsigned y = 0; y < 8; y++)
            for (unsigned x = 0; x < 8; x++) {
                unsigned b = tb[y * 4 + x / 2], v = x & 1 ? b & 15 : b >> 4;
                unsigned xx = wd & 0x800 ? 7 - x : x, yy = wd & 0x1000 ? 7 - y : y;
                px[((i / w) * 8 + yy) * maxw + (i % w) * 8 + xx] = (uint8_t)v;
            }
    }
    *W = w * 8; *H = h * 8;
    return 1;
}

static int body(int f, unsigned v) { return v == 5 || (f == MON && v == 2); }

/* the letters of the source frames that show them on their own */
static void learn(int f, const uint8_t *px, unsigned W, unsigned H)
{
    const struct font *ft = &F[f];
    const char *nm = ft->names;
    for (unsigned fr = 0; *nm && (fr + 1) * ft->rows <= H; fr++) {
        char name[16];
        unsigned len = 0;
        while (*nm && *nm != ' ' && len < 15) name[len++] = *nm++;
        name[len] = 0;
        while (*nm == ' ') nm++;
        unsigned s[16], e[16], runs = 0;
        for (unsigned x = 0; x < W && runs < 16; ) {
            int any = 0;
            for (unsigned y = 0; y < ft->rows; y++) any |= body(f, px[(fr * ft->rows + y) * W + x]);
            if (!any) { x++; continue; }
            s[runs] = x;
            while (x < W) {
                int b = 0;
                for (unsigned y = 0; y < ft->rows; y++) b |= body(f, px[(fr * ft->rows + y) * W + x]);
                if (!b) break;
                x++;
            }
            e[runs++] = x;
        }
        /* (the month names' letters touch in pairs: a run of two, its second letter 7 wide) */
        for (unsigned k = 0; f == MON && runs < len && k < runs && runs < 16; k++)
            if (e[k] - s[k] >= 14) {
                memmove(s + k + 1, s + k, (runs - k) * sizeof *s);
                memmove(e + k + 1, e + k, (runs - k) * sizeof *e);
                e[k] = e[k + 1] - 7; s[k + 1] = e[k];
                runs++;
            }
        if (runs != len) continue;
        for (unsigned k = 0; k < len; k++) {
            unsigned c = (unsigned char)name[k];
            if (c >= 128 || have[f][c] || e[k] - s[k] > 11) continue;
            struct glyph *g = &G[f][c];
            memset(g, 0, sizeof *g);
            g->w = e[k] - s[k];
            for (unsigned y = 0; y < ft->rows; y++)
                for (unsigned x = s[k]; x <= e[k] && x < W; x++) {
                    unsigned v = px[(fr * ft->rows + y) * W + x];
                    if (x == e[k] && body(f, v)) continue;   /* (the next letter, touching) */
                    g->px[y][x - s[k]] = (uint8_t)v;
                }
            have[f][c] = 1;
        }
    }
    /* the ones drawn here, at the rows the source's letters start on */
    unsigned top = 0;
    for (int c = 0; c < 128; c++)
        if (have[f][c]) {
            for (top = 0; top < ft->rows; top++) {
                int any = 0;
                for (unsigned x = 0; x < 12; x++) any |= body(f, G[f][c].px[top][x]);
                if (any) break;
            }
            break;
        }
    for (int k = 0; k < 4; k++) {
        const char *c = drawn[f][k][0], *r = drawn[f][k][1];
        if (!c || have[f][(unsigned char)*c]) continue;
        struct glyph *g = &G[f][(unsigned char)*c];
        memset(g, 0, sizeof *g);
        for (unsigned y = top; *r && y < ft->rows; y++, r += strlen(r) + 1)
            for (unsigned x = 0; r[x] && x < 12; x++) {
                if (r[x] != '.') g->px[y][x] = (uint8_t)(r[x] - '0');
                if (r[x] == '5' || r[x] == '2') if (x + 1 > g->w) g->w = x + 1;
            }
        have[f][(unsigned char)*c] = 1;
    }
}

/* a frame's text drawn into rows fr * rows of px (W wide) */
static void draw(int f, uint8_t *px, unsigned W, unsigned fr, const char *text)
{
    const struct font *ft = &F[f];
    unsigned total = 0, n = 0;
    for (const char *t = text; *t; t++) {
        unsigned c = (unsigned char)*t;
        if (c < 128 && have[f][c]) { total += G[f][c].w + (n ? 1 : 0); n++; }
    }
    unsigned x = ft->x0 ? ft->x0 : (total < W ? (W - total) / 2 : 0);
    for (const char *t = text; *t; t++) {
        unsigned c = (unsigned char)*t;
        if (c >= 128 || !have[f][c]) continue;
        const struct glyph *g = &G[f][c];
        for (unsigned y = 0; y < ft->rows; y++)
            for (unsigned i = 0; i <= g->w && i < 12; i++) {
                unsigned v = g->px[y][i];
                uint8_t *d = &px[(fr * ft->rows + y) * W + x + i];
                if (!v || x + i >= W) continue;
                if (body(f, v) || !body(f, *d)) *d = (uint8_t)v;   /* (a letter over the last one's shadow) */
            }
        x += g->w + 1;
    }
}

/* px (W x H) as a .map.jim, the source's palettes (pal: its 128 bytes); the size, 0 if it does not fit */
static uint32_t encode(const uint8_t *px, unsigned W, unsigned H, const uint8_t *pal, uint8_t *out, uint32_t room)
{
    unsigned w = W / 8, h = H / 8, count = 0;
    uint32_t mo_words = 0;
    static uint8_t tiles[2048][32];
    static uint16_t words[2048];
    if (w * h > 2048) return 0;
    for (unsigned i = 0; i < w * h; i++) {
        uint8_t t[32];
        for (unsigned y = 0; y < 8; y++)
            for (unsigned x = 0; x < 8; x += 2)
                t[y * 4 + x / 2] = (uint8_t)(px[((i / w) * 8 + y) * W + (i % w) * 8 + x] << 4 | px[((i / w) * 8 + y) * W + (i % w) * 8 + x + 1]);
        unsigned k;
        for (k = 0; k < count && memcmp(tiles[k], t, 32); k++) {}
        if (k == count) memcpy(tiles[count++], t, 32);
        words[mo_words++] = (uint16_t)k;
    }
    uint32_t po = 10 + 32u * count, mo = po + 128, size = mo + 4 + 2u * w * h;
    if (size > room) return 0;
    w32(out, po); w32(out + 4, mo); w16(out + 8, count);
    memcpy(out + 10, tiles, 32u * count);
    memcpy(out + po, pal, 128);
    w16(out + mo, w); w16(out + mo + 2, h);
    for (unsigned i = 0; i < w * h; i++) w16(out + mo + 4 + 2 * i, words[i]);
    return size;
}

uint32_t calart_make(int month_names, const uint8_t *src, uint32_t n, const char *const *text, unsigned frames,
                     uint8_t *out, uint32_t room)
{
    int f = month_names ? MON : OPP;
    static uint8_t px[80 * 16 * 64];
    unsigned W, H;
    if (!src || !decode(src, n, px, F[f].w, sizeof px / F[f].w, &W, &H) || W != F[f].w) return 0;
    uint32_t po = rd32(src);
    if (po + 128 > n) return 0;
    uint8_t pal[128];
    memcpy(pal, src + po, 128);
    memset(have[f], 0, sizeof have[f]);
    learn(f, px, W, H);
    if (frames * F[f].rows > sizeof px / W) return 0;
    memset(px, 0, (size_t)W * frames * F[f].rows);
    for (unsigned k = 0; k < frames; k++) if (text[k]) draw(f, px, W, k, text[k]);
    return encode(px, W, frames * F[f].rows, pal, out, room);
}
