/* NHL 95 PC's text overlay in its three stars (rules.three_stars, mods/stars.c), drawn over the cartridge's picture.
 *
 * The PC (src/engine/hud/checkwindow.c in NHL95PC): DrawTextOverlay (665AD) draws the overlay box at the view's top left, 0Ch in,
 * and AChh further right in the three stars (gsp 4): 7Bh x 4Bh of colour 10h with every other pixel of every other row in colour 9
 * (FillRectClipped, DitherRect), a 4 pixel black frame (FillRect 0), and its text lines (textline3, 1, 2, then 4, 5) centred on
 * the box's x + 3Eh, 12h apart from y + 0Fh for three lines (0Fh apart from + 0Bh for four, 0Dh from + 8 for five), each line in
 * SCOR3B.VFN in colour 25h and then in SCOR2B.VFN in colour 27h (the two fonts' pixels are the halves of one checkerboard). While
 * ovltimer is under 10h the box grows from its middle (a clip window of k * 42h by k * 2Ah either side of (box + 3Eh, box + 26h),
 * k = ovltimer), from 258h to 268h it shrinks the same way, with the frame only once the window is 3Eh wide; the text only at
 * full size. The lines of the three stars (assthreestars, 495B8): "EA Sports", "%s Star" (1st, 2nd, 3rd) and the star's name by
 * FormatPlayerName (61D48): "<abbr>#<number> <first> <last>", shortened while it is wider than 124 pixels in SCOR2B (the first
 * initial, then no first name, then the last name cut).
 *
 * Here the box keeps its distance from the picture's right and top (the PC's view is 320 wide: the box's x is its width - 88h).
 * The colours are the PC rink palette's (RINK.PAL, 15 bit). The fonts and palette are NHL 95 PC's own (its disc image or files
 * beside the program); without them nothing is drawn (the stars still skate out and the rink announcer, if on, says them). The
 * game is not touched: the overlay's timer and its star come from the game's RAM (stars_view_hook, each game frame). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "game.h"
#include "rules.h"
#include "overbar/cdimage.h"
#include "pcstars.h"

struct vfn { uint8_t *b; long n; int first, last, h; uint32_t width_at; };
static struct {
    SDL_atomic_t found, searched;
    struct vfn f2, f3;                       /* SCOR2B.VFN, SCOR3B.VFN */
    uint32_t pal[256];
    SDL_SpinLock lock;
    struct stars_view v;                     /* (the game's, copied each frame) */
} S;

static uint8_t *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = sz > 0 && sz < (1 << 20) ? malloc((size_t)sz) : NULL;
    if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); b = NULL; }
    fclose(f);
    if (b) *n = sz;
    return b;
}

static uint8_t *loose(const char *dir, const char *name, long *n)
{
    char path[1100], low[64];
    size_t k = 0;
    for (; name[k] && k < sizeof low - 1; k++) low[k] = (char)tolower((unsigned char)name[k]);
    low[k] = 0;
    const char *names[2] = { name, low };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] != '/' && dir[strlen(dir) - 1] != '\\' ? "/" : "", names[i]);
        uint8_t *b = slurp(path, n);
        if (b) return b;
    }
    return NULL;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* a 1 bit "FPC1" font (TextSetFont's header: first and last character, height; the width table's offset in the high word at 10h;
 * no advance, left or top tables in these two) */
static int vfn_ok(struct vfn *f, uint8_t *b, long n)
{
    if (!b || n < 0x20 || memcmp(b, "FPC1", 4)) return 0;
    f->b = b; f->n = n;
    f->first = b[4]; f->last = b[5]; f->h = b[7];
    f->width_at = le32(b + 0x10) >> 16;
    if (f->last < f->first || f->h <= 0 || f->h > 32 || f->width_at + (uint32_t)(f->last - f->first) >= (uint32_t)n
        || 0x20 + 4 * (long)(f->last - f->first + 1) > n || le32(b + 0x14) || le32(b + 0x18)) return 0;
    return 1;
}

static int vfn_width(const struct vfn *f, int c)              /* (TextWidthN: the width table's, spacing 0 in these) */
{
    c = (uint8_t)c - f->first;
    if (c < 0 || c > f->last - f->first) return 0;
    return f->b[f->width_at + (uint32_t)c] + f->b[8];
}

static int text_width(const struct vfn *f, const char *s)
{
    int w = 0;
    for (; *s; s++) w += vfn_width(f, *s);
    return w;
}

static int load(const char *dir, ob_cd *cd)
{
    static const char *const nm[3] = { "SCOR2B.VFN", "SCOR3B.VFN", "RINK.PAL" };
    uint8_t *b[3] = { 0 };
    long n[3] = { 0 };
    for (int k = 0; k < 3; k++) {
        if (cd) { n[k] = ob_cd_read_file(cd, nm[k], &b[k]); if (n[k] <= 0) { free(b[k]); b[k] = NULL; } }
        else b[k] = loose(dir, nm[k], &n[k]);
    }
    int ok = vfn_ok(&S.f2, b[0], n[0]) && vfn_ok(&S.f3, b[1], n[1]) && b[2] && n[2] >= 512;
    if (ok) {
        for (int c = 0; c < 256; c++) {
            int v = b[2][c * 2] | b[2][c * 2 + 1] << 8;
            S.pal[c] = 0xFF000000u | (uint32_t)((v & 31) * 255 / 31) << 16 | (uint32_t)((v >> 5 & 31) * 255 / 31) << 8 | (uint32_t)((v >> 10 & 31) * 255 / 31);
        }
        free(b[2]);
        return 1;
    }
    for (int k = 0; k < 3; k++) free(b[k]);
    memset(&S.f2, 0, sizeof S.f2);
    memset(&S.f3, 0, sizeof S.f3);
    return 0;
}

static int finder(void *arg)
{
    char *base = arg;
    int ok = load(base, NULL) || load(".", NULL);
    if (!ok) {
        static const char *const need[1] = { "SCOR2B.VFN" };
        ob_cd *cd = ob_cd_find(base, need, 1, NULL, 0);
        if (!cd) cd = ob_cd_find(".", need, 1, NULL, 0);
        if (cd) {
            ok = load(NULL, cd);
            if (ok && getenv("PCSTARS_LOG")) fprintf(stderr, "PC three stars: the overlay's fonts from %s\n", ob_cd_path(cd));
            ob_cd_close(cd);
        }
    }
    SDL_free(base);
    SDL_MemoryBarrierRelease();
    SDL_AtomicSet(&S.found, ok);
    SDL_AtomicSet(&S.searched, 1);
    return 0;
}

static void view_hook(const struct stars_view *v)
{
    SDL_AtomicLock(&S.lock);
    S.v = *v;
    SDL_AtomicUnlock(&S.lock);
}

void pcstars_start(void)
{
    static int started;
    if (started) return;
    started = 1;
    stars_view_hook = view_hook;
    char *base = SDL_GetBasePath();
    SDL_Thread *t = SDL_CreateThread(finder, "pcstars", base ? SDL_strdup(base) : SDL_strdup("."));
    if (base) SDL_free(base);
    if (t) SDL_DetachThread(t);
    else SDL_AtomicSet(&S.searched, 1);
}

void pcstars_wait(void) { while (!SDL_AtomicGet(&S.searched)) SDL_Delay(5); }
int pcstars_found(void) { return SDL_AtomicGet(&S.searched) && SDL_AtomicGet(&S.found); }

/* ---- drawing (the PC's 320 x 200 pixels one to one on the picture's) ---- */
struct clip { int x0, x1, y0, y1; };

static void put(uint32_t *pic, int pitch, const struct clip *c, int x, int y, uint32_t rgb)
{
    if (x >= c->x0 && x < c->x1 && y >= c->y0 && y < c->y1) pic[(long)y * pitch + x] = rgb;
}

static void glyphs(uint32_t *pic, int pitch, const struct clip *c, const struct vfn *f, const char *s, int x, int y, uint32_t rgb)
{
    for (; *s; s++) {
        int k = (uint8_t)*s - f->first;
        if (k < 0 || k > f->last - f->first) continue;
        int w = f->b[f->width_at + (uint32_t)k];
        uint32_t o = le32(f->b + 0x20 + 4 * k);
        int bpr = (w + 7) >> 3;
        if (o && o + (uint32_t)(bpr * f->h) <= (uint32_t)f->n)
            for (int r = 0; r < f->h; r++)
                for (int i = 0; i < w; i++)
                    if (f->b[o + (uint32_t)(r * bpr + (i >> 3))] & (0x80 >> (i & 7))) put(pic, pitch, c, x + i, y + r, rgb);
        x += w + f->b[8];
    }
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"   /* (cut to the buffer on purpose; the sanitizer build's GCC warned) */
/* FormatPlayerName: "<abbr>#<number> <first> <last>", shortened to 124 pixels of SCOR2B */
static void format_name(char *out, size_t n, const struct stars_view *v)
{
    char first[32], last[32], cut[32];
    const char *sp = strchr(v->name, ' ');
    size_t fl = sp ? (size_t)(sp - v->name) : 0;
    if (fl >= sizeof first) fl = sizeof first - 1;
    memcpy(first, v->name, fl);
    first[fl] = 0;
    snprintf(last, sizeof last, "%s", sp ? sp + 1 : v->name);
    snprintf(out, n, "%s#%d %s %s%s", v->abbr, v->number, first, last, "");
    if (text_width(&S.f2, out) <= 124) return;
    snprintf(out, n, "%s#%d %c. %s%s", v->abbr, v->number, first[0], last, "");
    if (text_width(&S.f2, out) <= 124) return;
    snprintf(out, n, "%s#%d %s%s", v->abbr, v->number, last, "");
    if (text_width(&S.f2, out) <= 124) return;
    snprintf(out, n, "%s#%d %s", v->abbr, v->number, "");
    int room = 124 - text_width(&S.f2, out);
    snprintf(cut, sizeof cut, "%s", last);
    size_t len = strlen(cut);
    while (len > 0 && text_width(&S.f2, cut) > room) cut[--len] = 0;
    snprintf(out, n, "%s#%d %s%s", v->abbr, v->number, cut, "");
}
#pragma GCC diagnostic pop

void pcstars_present(uint32_t *pic, int w, int h, int pitch)
{
    if (!pcstars_found() || !stars_on()) return;
    struct stars_view v;
    SDL_AtomicLock(&S.lock);
    v = S.v;
    SDL_AtomicUnlock(&S.lock);
    if (!v.on || v.ovl < 0) return;
    SDL_MemoryBarrierAcquire();
    int d = v.ovl < 0x10 ? v.ovl - 0x10 : v.ovl <= 0x100 ? 0 : v.ovl >= 0x258 ? 0x258 - v.ovl : 0;
    int x = w - 0x88, y = 0xC, x2 = x + 0x7B, y2 = y + 0x4B, hw = 0;
    struct clip all = { 0, w, 0, h }, c = all;
    if (d < 0) {                                              /* (growing or shrinking: the clip window) */
        int k = d + 0x10;
        hw = k * 0x42 / 16;
        int hh = k * 0x2A / 16;
        c.x0 = x + 0x3E - hw; c.x1 = x + 0x3E + hw; c.y0 = y + 0x26 - hh; c.y1 = y + 0x26 + hh;
        if (c.x0 < 0) c.x0 = 0;
        if (c.y0 < 0) c.y0 = 0;
        if (c.x1 > w) c.x1 = w;
        if (c.y1 > h) c.y1 = h;
    }
    for (int py = y; py < y2; py++)                           /* FillRectClipped 10h, DitherRect 9 */
        for (int px = x; px < x2; px++) put(pic, pitch, &c, px, py, S.pal[((py - y) & 1) && !((px - x) & 1) ? 9 : 0x10]);
    if (d == 0 || hw >= 0x3E) {                               /* the frame (FillRect 0, unclipped) */
        for (int py = y - 4; py < y2 + 4; py++)
            for (int px = x - 4; px < x2 + 4; px++)
                if (py < y || py >= y2 || px < x || px >= x2) put(pic, pitch, &all, px, py, S.pal[0]);
    }
    if (d < 0) return;
    static const char *const ord[3] = { "1st", "2nd", "3rd" };
    char l1[16] = "", l2[64] = "";
    const char *l3 = "EA Sports";
    if (v.star >= 0 && v.star < 3) {
        snprintf(l1, sizeof l1, "%s Star", ord[v.star]);
        format_name(l2, sizeof l2, &v);
    }
    const char *lines[3] = { l3, l1, l2 };
    int cx = x + 0x3E;
    for (int f = 0; f < 2; f++) {                             /* SCOR3B in 25h, then SCOR2B in 27h */
        const struct vfn *F = f ? &S.f2 : &S.f3;
        uint32_t rgb = S.pal[f ? 0x27 : 0x25];
        int ly = y + 0xF;
        for (int i = 0; i < 3; i++) {
            if (!lines[i][0]) continue;
            glyphs(pic, pitch, &all, F, lines[i], cx - text_width(F, lines[i]) / 2, ly, rgb);
            ly += 0x12;
        }
    }
}
