/* The Controls window (Windows: controls_win.c), adapted from the NHL 95 PC port's Input bindings window: a tab for the controllers,
 * one for each keyboard player and one for the mouse, a row for each of the pad's buttons and for the extra buttons (mods/extrabuttons/padx.c),
 * and a picker for the controller and mouse buttons. It writes the settings the pads read (overbar/plat_pads.h: pad<N>.<button>,
 * controller.<button>, and the port's mouse.left / mouse.right / mouse.middle), then apply reloads them. Elsewhere Input >
 * Controllers is Overbar's controller setup screen, and settings.ini maps the extras. */
#pragma once
#include "overbar/plat_pads.h"

typedef struct controls_cfg {
    const ob_pad_button *b;            /* the buttons: the first four the directions, the extras (b[i].extra) last */
    int n;
    const char *(*get)(const char *key, const char *def);
    void (*set)(const char *key, const char *value);
    void (*apply)(void);               /* the settings written: save them and reload the pads */
} controls_cfg;

/* the mouse's three buttons (left, right, middle) from settings: each the index + 1 of the button it presses in b (0: none) */
void controls_mouse(const controls_cfg *c, int mouse_btn[3]);
/* 1 when this build has the window (Windows); it runs modal until Apply or Cancel. parent: the game's window (HWND) or NULL */
int controls_open(const controls_cfg *c, void *parent);
