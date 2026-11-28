/* The Game page's "Sound limit" row (native/sfxall.c): the cartridge's sound driver as it is (5 FM channels, one PCM
 * channel, 8 track slots: sounds cut or refused), or every sound played, by a copy of the driver on chips of the host's own. */
#pragma once
#include <stdint.h>

void sfxall_start(void);                     /* follow the game's sound events (cd_event_hook, after segacd_start's) */
void sfxall_set(int on);                     /* 0 the cartridge's (limited), 1 all sounds */
int sfxall_get(void);
void sfxall_set_check(int on);               /* testing: the copy with the cartridge's limits, checked against the game's driver every frame */
uint8_t sfxall_ym(int port, uint8_t v);      /* a YM2612 port write of the game's on its way to the chip: v, or its key on / sample kept off */
void sfxall_mix(int16_t *out, int frames, unsigned rate);   /* (each frame heard, the game's thread) the copy's sound into it; out NULL: none kept */
void sfxall_report(void);                    /* (SFXALL_LOG) what was cut or refused, to stderr */
