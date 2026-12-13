/* The Controls window (Windows), the NHL 95 PC port's Input bindings window (NHL95PC port/bindings_win.c) adapted to the Genesis pad:
 * a flat dark panel with a title bar to drag it by, one tab for each way to play (the controllers, the keyboard's two players, the
 * mouse), a row for each of the pad's buttons and then the extra buttons (mods/extrabuttons/padx.c), and a picker of buttons for the controllers and
 * the mouse. Everything is painted by hand into one window. It is modal: it runs its own message loop on the window's thread, so the
 * picture stands still until Apply or Cancel. It reads and writes the settings the pads read (controls.h). */
#ifdef _WIN32
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <SDL.h>
#include "controls.h"

#define DW 620                                  /* the width of the window */
#define TITLE_H 44
#define TABS_H 38
#define ROW_H 30
#define MAXB 32
#define TRIG_L 100                              /* (Overbar's names for the triggers: lefttrigger, righttrigger) */
#define TRIG_R 101
#define NONE (-1)

#define C_BG RGB(32, 33, 36)
#define C_BOX RGB(41, 42, 46)
#define C_LINE RGB(60, 64, 67)
#define C_BTN RGB(48, 50, 54)
#define C_BTNH RGB(64, 67, 72)
#define C_LISTEN RGB(30, 52, 80)
#define C_TEXT RGB(232, 234, 237)
#define C_SEC RGB(154, 160, 166)
#define C_ACCENT RGB(138, 180, 248)
#define C_WARN RGB(251, 188, 4)

enum { H_CLOSE, H_TAB, H_ROW, H_CHIP, H_RESET, H_CANCEL, H_APPLY };
typedef struct { RECT r; int kind, arg; } Hit;

static const controls_cfg *C;
static HWND dlg, owner;
static int kb[2][MAXB];                         /* the changes, until Apply: each keyboard player's SDL scancode for a button (0 none) */
static int ctl[MAXB];                           /* the controllers' button for it (SDL_CONTROLLER_BUTTON_*, TRIG_L / TRIG_R, NONE) */
static int ms[3];                               /* the mouse's left, right and middle: the button's index + 1 (0 none) */
static int cur;                                 /* 0 Controllers, 1 Keyboard player 1, 2 Keyboard player 2, 3 The mouse */
static int waiting = -1, pick = -1, hov = -1;    /* the keyboard row waiting for a key, the row that shows its buttons, the button under the pointer */
static HFONT fui, fsm, fbold, fmono;
static Hit hit[200];
static int nhit;
static HDC rdc;
static int rdraw;

static const char *const tabname[4] = { "Controllers", "Keyboard: player 1", "Keyboard: player 2", "The mouse" };
static const char *const msname[3] = { "Left button", "Right button", "Middle button" };

/* ---- the settings ---- */

static int ctl_from(const char *v)
{
    if (!v || !*v) return NONE;
    if (!strcmp(v, "lefttrigger")) return TRIG_L;
    if (!strcmp(v, "righttrigger")) return TRIG_R;
    int b = SDL_GameControllerGetButtonFromString(v);
    return b == SDL_CONTROLLER_BUTTON_INVALID ? NONE : b;
}
static const char *ctl_name(int v)
{
    if (v == TRIG_L) return "lefttrigger";
    if (v == TRIG_R) return "righttrigger";
    const char *n = v >= 0 ? SDL_GameControllerGetStringForButton((SDL_GameControllerButton)v) : NULL;
    return n ? n : "";
}
static int key_from(const char *v) { return v && *v ? (int)SDL_GetScancodeFromName(v) : 0; }

static void load(int defaults, int tab)
{
    char k[48];
    for (int i = 0; i < C->n && i < MAXB; i++) {
        for (int p = 0; p < 2; p++) {
            const char *def = p == 0 ? C->b[i].key1 : C->b[i].key2;
            if (defaults && tab != p + 1) continue;
            snprintf(k, sizeof k, "pad%d.%s", p + 1, C->b[i].name);
            kb[p][i] = key_from(defaults ? def : C->get(k, def));
        }
        if (i >= 4 && (!defaults || tab == 0)) {
            snprintf(k, sizeof k, "controller.%s", C->b[i].name);
            ctl[i] = ctl_from(defaults ? C->b[i].ctrl : C->get(k, C->b[i].ctrl ? C->b[i].ctrl : ""));
        }
    }
    if (!defaults || tab == 3) {
        if (defaults) {                                   /* (controls.c's defaults: left B, right C, middle A) */
            static const char *const d[3] = { "b", "c", "a" };
            for (int m = 0; m < 3; m++) { ms[m] = 0; for (int i = 4; i < C->n; i++) if (!strcmp(C->b[i].name, d[m])) ms[m] = i + 1; }
        } else controls_mouse(C, ms);
    }
}

static void save(void)
{
    char k[48];
    for (int i = 0; i < C->n && i < MAXB; i++) {
        for (int p = 0; p < 2; p++) {
            snprintf(k, sizeof k, "pad%d.%s", p + 1, C->b[i].name);
            C->set(k, kb[p][i] ? SDL_GetScancodeName((SDL_Scancode)kb[p][i]) : "");
        }
        if (i >= 4) { snprintf(k, sizeof k, "controller.%s", C->b[i].name); C->set(k, ctl_name(ctl[i])); }
    }
    static const char *const mk[3] = { "mouse.left", "mouse.right", "mouse.middle" };
    for (int m = 0; m < 3; m++) C->set(mk[m], ms[m] > 0 && ms[m] <= C->n ? C->b[ms[m] - 1].name : "");
    C->apply();
}

/* ---- names ---- */

/* a row's button: its name on the screen ("A", "Start", the extras' own) and what it does in the game */
static void label(int i, char *o, size_t n)
{
    static const char *const dir[4] = { "Up", "Down", "Left", "Right" };
    if (i < 4) { snprintf(o, n, "%s", dir[i]); return; }
    if (C->b[i].extra) { snprintf(o, n, "%s", C->b[i].role ? C->b[i].role : C->b[i].name); return; }
    if (!strcmp(C->b[i].name, "start")) { snprintf(o, n, "%s", "Start"); return; }
    if (!strcmp(C->b[i].name, "mode")) { snprintf(o, n, "%s", "Mode"); return; }
    snprintf(o, n, "%s", C->b[i].name);
    for (char *q = o; *q; q++) *q = (char)toupper((unsigned char)*q);
}
static const char *does(int i)
{
    static const struct { const char *name, *what; } d[] = {
        { "a", "Hook, hold; held: line change" }, { "b", "Pass, switch player; held: the goalie" },
        { "c", "Shoot, check" }, { "start", "Pause" }, { "x", "Not read by the game" }, { "y", "Not read by the game" },
        { "z", "Not read by the game" }, { "mode", "Not read by the game" },
        { "goalie", "Switch to your goalie (manual)" }, { "goalie_mode", "Your goalie: manual or auto" },
        { "line_a", "Change to the line box's A line" }, { "line_b", "Change to the line box's B line" },
        { "line_c", "Change to the line box's C line" },
    };
    for (size_t k = 0; k < sizeof d / sizeof d[0]; k++) if (!strcmp(C->b[i].name, d[k].name)) return d[k].what;
    return "";
}

static void ctl_text(int v, char *o, size_t n)
{
    static const char *const pad[] = { "A", "B", "X", "Y", "Back", "Guide", "Start", "Left stick press", "Right stick press", "Left shoulder",
                                       "Right shoulder", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Misc", "Paddle 1", "Paddle 2",
                                       "Paddle 3", "Paddle 4", "Touchpad" };
    if (v == NONE) snprintf(o, n, "%s", "Not set");
    else if (v == TRIG_L) snprintf(o, n, "%s", "Left trigger");
    else if (v == TRIG_R) snprintf(o, n, "%s", "Right trigger");
    else if (v >= 0 && v < (int)(sizeof pad / sizeof pad[0])) snprintf(o, n, "%s", pad[v]);
    else snprintf(o, n, "Button %d", v);
}

static void val_text(int t, int i, char *o, size_t n)
{
    if (t == 0) { ctl_text(ctl[i], o, n); return; }
    if (t == 3) {
        if (ms[i] > 0 && ms[i] <= C->n) label(ms[i] - 1, o, n); else snprintf(o, n, "%s", "Not set");
        return;
    }
    int k = kb[t - 1][i];
    snprintf(o, n, "%s", k ? SDL_GetScancodeName((SDL_Scancode)k) : "Not set");
    if (!o[0]) snprintf(o, n, "Key %d", k);
}

/* the XT scan code a key's message carries (0x100: extended) as SDL's scancode */
static int sdl_key(int xt)
{
    static const unsigned char plain[0x59] = {
        [0x01] = SDL_SCANCODE_ESCAPE, [0x02] = SDL_SCANCODE_1, [0x03] = SDL_SCANCODE_2, [0x04] = SDL_SCANCODE_3, [0x05] = SDL_SCANCODE_4,
        [0x06] = SDL_SCANCODE_5, [0x07] = SDL_SCANCODE_6, [0x08] = SDL_SCANCODE_7, [0x09] = SDL_SCANCODE_8, [0x0A] = SDL_SCANCODE_9,
        [0x0B] = SDL_SCANCODE_0, [0x0C] = SDL_SCANCODE_MINUS, [0x0D] = SDL_SCANCODE_EQUALS, [0x0E] = SDL_SCANCODE_BACKSPACE,
        [0x0F] = SDL_SCANCODE_TAB, [0x10] = SDL_SCANCODE_Q, [0x11] = SDL_SCANCODE_W, [0x12] = SDL_SCANCODE_E, [0x13] = SDL_SCANCODE_R,
        [0x14] = SDL_SCANCODE_T, [0x15] = SDL_SCANCODE_Y, [0x16] = SDL_SCANCODE_U, [0x17] = SDL_SCANCODE_I, [0x18] = SDL_SCANCODE_O,
        [0x19] = SDL_SCANCODE_P, [0x1A] = SDL_SCANCODE_LEFTBRACKET, [0x1B] = SDL_SCANCODE_RIGHTBRACKET, [0x1C] = SDL_SCANCODE_RETURN,
        [0x1D] = SDL_SCANCODE_LCTRL, [0x1E] = SDL_SCANCODE_A, [0x1F] = SDL_SCANCODE_S, [0x20] = SDL_SCANCODE_D, [0x21] = SDL_SCANCODE_F,
        [0x22] = SDL_SCANCODE_G, [0x23] = SDL_SCANCODE_H, [0x24] = SDL_SCANCODE_J, [0x25] = SDL_SCANCODE_K, [0x26] = SDL_SCANCODE_L,
        [0x27] = SDL_SCANCODE_SEMICOLON, [0x28] = SDL_SCANCODE_APOSTROPHE, [0x29] = SDL_SCANCODE_GRAVE, [0x2A] = SDL_SCANCODE_LSHIFT,
        [0x2B] = SDL_SCANCODE_BACKSLASH, [0x2C] = SDL_SCANCODE_Z, [0x2D] = SDL_SCANCODE_X, [0x2E] = SDL_SCANCODE_C, [0x2F] = SDL_SCANCODE_V,
        [0x30] = SDL_SCANCODE_B, [0x31] = SDL_SCANCODE_N, [0x32] = SDL_SCANCODE_M, [0x33] = SDL_SCANCODE_COMMA, [0x34] = SDL_SCANCODE_PERIOD,
        [0x35] = SDL_SCANCODE_SLASH, [0x36] = SDL_SCANCODE_RSHIFT, [0x37] = SDL_SCANCODE_KP_MULTIPLY, [0x38] = SDL_SCANCODE_LALT,
        [0x39] = SDL_SCANCODE_SPACE, [0x3A] = SDL_SCANCODE_CAPSLOCK, [0x3B] = SDL_SCANCODE_F1, [0x3C] = SDL_SCANCODE_F2,
        [0x3D] = SDL_SCANCODE_F3, [0x3E] = SDL_SCANCODE_F4, [0x3F] = SDL_SCANCODE_F5, [0x40] = SDL_SCANCODE_F6, [0x41] = SDL_SCANCODE_F7,
        [0x42] = SDL_SCANCODE_F8, [0x43] = SDL_SCANCODE_F9, [0x44] = SDL_SCANCODE_F10, [0x45] = SDL_SCANCODE_NUMLOCKCLEAR,
        [0x46] = SDL_SCANCODE_SCROLLLOCK, [0x47] = SDL_SCANCODE_KP_7, [0x48] = SDL_SCANCODE_KP_8, [0x49] = SDL_SCANCODE_KP_9,
        [0x4A] = SDL_SCANCODE_KP_MINUS, [0x4B] = SDL_SCANCODE_KP_4, [0x4C] = SDL_SCANCODE_KP_5, [0x4D] = SDL_SCANCODE_KP_6,
        [0x4E] = SDL_SCANCODE_KP_PLUS, [0x4F] = SDL_SCANCODE_KP_1, [0x50] = SDL_SCANCODE_KP_2, [0x51] = SDL_SCANCODE_KP_3,
        [0x52] = SDL_SCANCODE_KP_0, [0x53] = SDL_SCANCODE_KP_PERIOD, [0x56] = SDL_SCANCODE_NONUSBACKSLASH, [0x57] = SDL_SCANCODE_F11,
        [0x58] = SDL_SCANCODE_F12,
    };
    static const struct { int xt, sc; } ext[] = {
        { 0x1C, SDL_SCANCODE_KP_ENTER }, { 0x1D, SDL_SCANCODE_RCTRL }, { 0x35, SDL_SCANCODE_KP_DIVIDE }, { 0x37, SDL_SCANCODE_PRINTSCREEN },
        { 0x38, SDL_SCANCODE_RALT }, { 0x47, SDL_SCANCODE_HOME }, { 0x48, SDL_SCANCODE_UP }, { 0x49, SDL_SCANCODE_PAGEUP },
        { 0x4B, SDL_SCANCODE_LEFT }, { 0x4D, SDL_SCANCODE_RIGHT }, { 0x4F, SDL_SCANCODE_END }, { 0x50, SDL_SCANCODE_DOWN },
        { 0x51, SDL_SCANCODE_PAGEDOWN }, { 0x52, SDL_SCANCODE_INSERT }, { 0x53, SDL_SCANCODE_DELETE }, { 0x5B, SDL_SCANCODE_LGUI },
        { 0x5C, SDL_SCANCODE_RGUI }, { 0x5D, SDL_SCANCODE_APPLICATION },
    };
    if (xt & 0x100) {
        for (size_t k = 0; k < sizeof ext / sizeof ext[0]; k++) if (ext[k].xt == (xt & 0xFF)) return ext[k].sc;
        return 0;
    }
    return xt > 0 && xt < (int)sizeof plain ? plain[xt] : 0;
}

/* a key Overbar keeps for itself (the menu, Back, the stats, the on-screen keyboard) */
static int host_key(int sc)
{
    return sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_GRAVE || sc == SDL_SCANCODE_BACKSPACE || sc == SDL_SCANCODE_F9 || sc == SDL_SCANCODE_F12;
}

/* the rows a tab has: the controllers have no directions (the stick and the D-pad), the mouse its three buttons */
static int rows(int t) { return t == 3 ? 3 : t == 0 ? C->n - 4 : C->n; }
static int row_button(int t, int r) { return t == 0 ? r + 4 : r; }
static int *slot(int t, int i) { return t == 0 ? &ctl[i] : t == 3 ? &ms[i] : &kb[t - 1][i]; }

/* ---- painting ---- */

static void fillrr(RECT *r, COLORREF fill, COLORREF line, int rad)
{
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = CreatePen(PS_SOLID, 1, line);
    HGDIOBJ ob = SelectObject(rdc, b), op = SelectObject(rdc, p);
    RoundRect(rdc, r->left, r->top, r->right, r->bottom, rad, rad);
    SelectObject(rdc, ob); SelectObject(rdc, op);
    DeleteObject(b); DeleteObject(p);
}

static void hline(int x0, int x1, int y, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ o = SelectObject(rdc, p);
    MoveToEx(rdc, x0, y, NULL); LineTo(rdc, x1, y);
    SelectObject(rdc, o); DeleteObject(p);
}

static void text(HFONT f, COLORREF c, int x, int y, int w, int h, const char *s, UINT fl)
{
    RECT r = { x, y, x + w, y + h };
    SelectObject(rdc, f);
    SetTextColor(rdc, c);
    DrawTextA(rdc, s, -1, &r, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

static int addhit(RECT *r, int kind, int arg)
{
    if (kind < 0 || nhit >= 200) return -1;
    hit[nhit].r = *r; hit[nhit].kind = kind; hit[nhit].arg = arg;
    return nhit++;
}

/* style: 0 plain, 1 waiting or picking (blue), 3 the main button */
static void button(int x, int y, int w, int h, const char *s, int kind, int arg, int style, UINT align)
{
    RECT r = { x, y, x + w, y + h };
    int i = addhit(&r, kind, arg);
    COLORREF fill, line, tc;
    if (!rdraw) return;
    fill = style == 1 ? C_LISTEN : (i >= 0 && i == hov) ? C_BTNH : C_BTN;
    line = (style == 1 || style == 3) ? C_ACCENT : C_LINE;
    tc = (style == 1 || style == 3) ? C_ACCENT : C_TEXT;
    fillrr(&r, fill, line, 8);
    text(kind == H_ROW ? fmono : fui, tc, x + 10, y, w - 20, h, s, align);
}

/* the buttons to choose from for a controller or mouse row */
static int chips(int y, int i)
{
    char names[40][32];
    int vals[40], n = 0, x = 16;
    vals[n] = cur == 3 ? 0 : NONE; snprintf(names[n++], 32, "%s", "Not set");
    if (cur == 3) {
        for (int b = 4; b < C->n && n < 40; b++) { vals[n] = b + 1; label(b, names[n++], 32); }
    } else {
        for (int b = 0; b <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT && n < 40; b++) {
            if (b >= SDL_CONTROLLER_BUTTON_DPAD_UP) continue;           /* (the D-pad moves the player) */
            vals[n] = b; ctl_text(b, names[n++], 32);
        }
        vals[n] = TRIG_L; snprintf(names[n++], 32, "%s", "Left trigger");
        vals[n] = TRIG_R; snprintf(names[n++], 32, "%s", "Right trigger");
    }
    y += 6;
    SelectObject(rdc, fui);
    for (int k = 0; k < n; k++) {
        SIZE sz;
        GetTextExtentPoint32A(rdc, names[k], (int)strlen(names[k]), &sz);
        int w = sz.cx + 22;
        if (x + w > DW - 16) { x = 16; y += 30; }
        button(x, y, w, 24, names[k], H_CHIP, vals[k], *slot(cur, i) == vals[k] ? 1 : 0, DT_CENTER);
        x += w + 6;
    }
    return y + 34;
}

/* lays the window out (and paints it when draw is set); returns the height it needs */
static int render(HDC dc, int draw)
{
    char t[128], u[96];
    int y, x, i;
    rdc = dc; rdraw = draw; nhit = 0;
    SetBkMode(dc, TRANSPARENT);

    /* the title bar */
    if (draw) {
        HBRUSH gb = CreateSolidBrush(C_SEC);
        for (i = 0; i < 6; i++) { RECT d = { 14 + (i & 1) * 6, 14 + (i >> 1) * 6, 17 + (i & 1) * 6, 17 + (i >> 1) * 6 }; FillRect(dc, &d, gb); }
        DeleteObject(gb);
        text(fbold, C_TEXT, 34, 0, 300, TITLE_H, "Controls", DT_LEFT);
    }
    { RECT r = { DW - 44, 8, DW - 12, 36 }; int h = addhit(&r, H_CLOSE, 0);
      if (draw) {
          HPEN p = CreatePen(PS_SOLID, 2, C_SEC);
          HGDIOBJ op;
          if (h == hov) fillrr(&r, C_BTNH, C_BTNH, 8);
          op = SelectObject(dc, p);
          MoveToEx(dc, DW - 34, 16, NULL); LineTo(dc, DW - 22, 28);
          MoveToEx(dc, DW - 22, 16, NULL); LineTo(dc, DW - 34, 28);
          SelectObject(dc, op); DeleteObject(p);
      } }
    if (draw) hline(0, DW, TITLE_H, C_LINE);

    /* the tabs */
    SelectObject(dc, fui);
    x = 16;
    for (i = 0; i < 4; i++) {
        SIZE sz;
        RECT r;
        GetTextExtentPoint32A(dc, tabname[i], (int)strlen(tabname[i]), &sz);
        int w = sz.cx + 26;
        r.left = x; r.top = TITLE_H; r.right = x + w; r.bottom = TITLE_H + TABS_H;
        addhit(&r, H_TAB, i);
        if (draw) {
            text(fui, i == cur ? C_TEXT : C_SEC, x, TITLE_H, w, TABS_H - 2, tabname[i], DT_CENTER);
            if (i == cur) { RECT u2 = { x, TITLE_H + TABS_H - 2, x + w, TITLE_H + TABS_H }; HBRUSH ab = CreateSolidBrush(C_ACCENT); FillRect(dc, &u2, ab); DeleteObject(ab); }
        }
        x += w + 2;
    }
    y = TITLE_H + TABS_H;
    if (draw) hline(0, DW, y, C_LINE);

    const char *hint = cur == 0 ? "Click a button, then pick the controller's button. Every controller uses these."
                     : cur == 3 ? "Click a mouse button, then pick the pad's button it presses. The pointer steers the player."
                     : cur == 2 ? "Click a button, then press the key. Backspace clears it. For two on one keyboard."
                     : "Click a button, then press the key. Backspace clears it.";
    if (draw) text(fsm, C_SEC, 16, y + 6, DW - 32, 22, hint, DT_LEFT);
    y += 32;

    /* the rows: the pad's, then the extra buttons */
    int extras_on = !strcmp(C->get("rules.extra_buttons", "off"), "on");
    for (int r = 0; r < rows(cur); r++) {
        int b = cur == 3 ? r : row_button(cur, r), first_extra = cur != 3 && C->b[b].extra && (b == 0 || !C->b[b - 1].extra);
        if (first_extra) {
            y += 8;
            if (draw) {
                text(fbold, C_TEXT, 16, y, 200, 26, "Extra buttons", DT_LEFT);
                text(fsm, extras_on ? C_SEC : C_WARN, 150, y, DW - 166, 26,
                     extras_on ? "One press does what a hold or the pause menu does."
                               : "Off on the Game page: these do nothing until it is on.", DT_LEFT);
            }
            y += 28;
        }
        if (cur == 3) snprintf(t, sizeof t, "%s", msname[r]); else label(b, t, sizeof t);
        if (draw) text(fui, C_TEXT, 16, y, 150, ROW_H, t, DT_LEFT);
        if (waiting == r) snprintf(u, sizeof u, "%s", "Press a key...");
        else val_text(cur, b, u, sizeof u);
        button(170, y + 2, 200, ROW_H - 4, u, H_ROW, r, (waiting == r || pick == r) ? 1 : 0, DT_LEFT);
        if (draw) {
            int v = *slot(cur, b), same = -1;
            int empty = cur == 0 ? v == NONE : v == 0;
            for (int q = 0; q < rows(cur) && !empty; q++) {
                int qb = cur == 3 ? q : row_button(cur, q);
                if (q != r && *slot(cur, qb) == v) { same = qb; break; }
            }
            if (same >= 0 && cur != 3) {
                label(same, u, sizeof u);
                snprintf(t, sizeof t, "Also used by %s", u);
                text(fsm, C_WARN, 378, y, DW - 394, ROW_H, t, DT_LEFT);
            } else if (cur == 1 || cur == 2 ? host_key(v) : 0)
                text(fsm, C_WARN, 378, y, DW - 394, ROW_H, "Overbar uses this key too", DT_LEFT);
            else if (cur != 3)
                text(fsm, C_SEC, 378, y, DW - 394, ROW_H, does(b), DT_LEFT);
        }
        y += ROW_H;
        if (draw) hline(16, DW - 16, y - 1, C_LINE);
        if (pick == r && (cur == 0 || cur == 3)) y = chips(y, b);
    }
    y += 12;

    /* the buttons */
    if (draw) hline(0, DW, y, C_LINE);
    y += 12;
    button(16, y, 170, 30, "Reset this tab", H_RESET, 0, 0, DT_CENTER);
    button(DW - 16 - 90, y, 90, 30, "Apply", H_APPLY, 0, 3, DT_CENTER);
    button(DW - 16 - 90 - 8 - 90, y, 90, 30, "Cancel", H_CANCEL, 0, 0, DT_CENTER);
    return y + 30 + 12;
}

static void relayout(void)
{
    RECT r, wa;
    HDC dc = GetDC(dlg);
    int h = render(dc, 0);
    ReleaseDC(dlg, dc);
    GetWindowRect(dlg, &r);
    if (h != r.bottom - r.top) {
        int y = r.top;
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) {                 /* all of it on the screen */
            if (y + h > wa.bottom) y = wa.bottom - h;
            if (y < wa.top) y = wa.top;
        }
        SetWindowPos(dlg, 0, r.left, y, DW, h, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowRgn(dlg, CreateRoundRectRgn(0, 0, DW + 1, h + 1, 18, 18), TRUE);
    }
    InvalidateRect(dlg, NULL, FALSE);
}

static void paint(void)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(dlg, &ps), m = CreateCompatibleDC(dc);
    RECT c;
    HBRUSH bg = CreateSolidBrush(C_BG);
    GetClientRect(dlg, &c);
    HBITMAP bm = CreateCompatibleBitmap(dc, c.right, c.bottom);
    HGDIOBJ ob = SelectObject(m, bm);
    FillRect(m, &c, bg);
    render(m, 1);
    {   /* the outline */
        HPEN p = CreatePen(PS_SOLID, 1, C_LINE);
        HGDIOBJ op = SelectObject(m, p), obr = SelectObject(m, GetStockObject(NULL_BRUSH));
        RoundRect(m, 0, 0, c.right, c.bottom, 18, 18);
        SelectObject(m, op); SelectObject(m, obr); DeleteObject(p);
    }
    BitBlt(dc, 0, 0, c.right, c.bottom, m, 0, 0, SRCCOPY);
    SelectObject(m, ob);
    DeleteObject(bm); DeleteObject(bg); DeleteDC(m);
    EndPaint(dlg, &ps);
}

/* ---- behaviour ---- */

static int hit_at(int x, int y)
{
    for (int i = nhit - 1; i >= 0; i--)
        if (x >= hit[i].r.left && x < hit[i].r.right && y >= hit[i].r.top && y < hit[i].r.bottom) return i;
    return -1;
}

static void close_dlg(void)
{
    if (owner) EnableWindow(owner, TRUE);                                       /* before the window goes, so no other program is brought up */
    DestroyWindow(dlg);
}

static void apply(void) { save(); close_dlg(); }

static void click(int x, int y)
{
    int i = hit_at(x, y);
    if (i < 0) { waiting = pick = -1; relayout(); return; }
    switch (hit[i].kind) {
    case H_CLOSE: case H_CANCEL: close_dlg(); return;
    case H_APPLY: apply(); return;
    case H_TAB: cur = hit[i].arg; waiting = pick = -1; break;
    case H_ROW:
        if (cur == 1 || cur == 2) { waiting = waiting == hit[i].arg ? -1 : hit[i].arg; pick = -1; }
        else { pick = pick == hit[i].arg ? -1 : hit[i].arg; waiting = -1; }
        break;
    case H_CHIP:
        if (pick >= 0) *slot(cur, cur == 3 ? pick : row_button(cur, pick)) = hit[i].arg;
        pick = -1;
        break;
    case H_RESET: load(1, cur); waiting = pick = -1; break;
    }
    relayout();
}

static LRESULT CALLBACK dlg_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: {
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
        ScreenToClient(h, &p);
        return (p.y >= 0 && p.y < TITLE_H && p.x < DW - 48) ? HTCAPTION : HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        int i = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        if (i != hov) {
            TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
            hov = i;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE: hov = -1; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_LBUTTONDOWN: SetFocus(h); click((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (waiting >= 0) {                                                      /* every key, Alt and F10 included, is a binding here */
            int xt = (int)((lp >> 16) & 0xFF) | ((lp & (1 << 24)) ? 0x100 : 0);
            int sc = wp == VK_BACK ? 0 : sdl_key(xt);
            if (wp == VK_BACK || sc) *slot(cur, waiting) = sc;
            waiting = -1;
            relayout();
            return 0;
        }
        if (wp == VK_ESCAPE) { close_dlg(); return 0; }
        if (wp == VK_RETURN) { apply(); return 0; }
        if (m == WM_SYSKEYDOWN) return 0;
        break;
    case WM_CHAR: case WM_SYSCHAR: case WM_KEYUP: case WM_SYSKEYUP: return 0;
    case WM_SYSCOMMAND: if ((wp & 0xFFF0) == SC_KEYMENU) return 0; break;
    case WM_KILLFOCUS: if (waiting >= 0) { waiting = -1; relayout(); } break;
    case WM_DESTROY: dlg = 0; return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

int controls_open(const controls_cfg *c, void *parent)
{
    static int registered;
    RECT pr;
    MSG m;
    int x = 100, y = 60, r = 1;
    if (dlg) return 1;
    if (!c || c->n > MAXB) return 0;
    if (!registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = dlg_proc; wc.hInstance = GetModuleHandle(0); wc.hCursor = LoadCursor(0, IDC_ARROW);
        wc.lpszClassName = "NHL94Controls";
        RegisterClassA(&wc);
        fui = CreateFontA(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        fsm = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        fbold = CreateFontA(-17, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        fmono = CreateFontA(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Consolas");
        registered = 1;
    }
    C = c;
    load(0, 0);
    cur = 0;
    waiting = pick = hov = -1;
    owner = (HWND)parent;
    if (owner && GetWindowRect(owner, &pr)) { x = pr.left + (pr.right - pr.left - DW) / 2; y = pr.top + 40; if (x < 0) x = 0; }
    dlg = CreateWindowExA(0, "NHL94Controls", "Controls", WS_POPUP, x, y, DW, 600, owner, 0, GetModuleHandle(0), 0);
    if (!dlg) { fprintf(stderr, "Controls window: error %lu\n", (unsigned long)GetLastError()); return 0; }
    relayout();
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(dlg);
    if (owner) EnableWindow(owner, FALSE);
    while (dlg && (r = GetMessage(&m, 0, 0, 0)) > 0) { TranslateMessage(&m); DispatchMessage(&m); }
    if (dlg) close_dlg();
    if (r == 0) PostQuitMessage((int)m.wParam);
    if (owner) { EnableWindow(owner, TRUE); SetForegroundWindow(owner); }
    owner = 0;
    return 1;
}
#endif
typedef int controls_win_empty;                /* (a translation unit with nothing in it elsewhere) */
