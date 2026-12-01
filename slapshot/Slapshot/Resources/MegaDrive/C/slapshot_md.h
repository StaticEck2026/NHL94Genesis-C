/*
 * Slapshot Mega Drive C runtime: a small hardware library for C modules that run on the emulated
 * 68000. Build modules with any m68k GCC (m68k-elf-gcc, m68k-linux-gnu-gcc); Slapshot supplies the
 * start-up code, the cartridge header, the linker script and 68000 versions of the 32-bit
 * multiply and divide helpers.
 *
 * Variables a module wants to share with Lua scripts are ordinary globals: Slapshot reads the
 * symbol table of the linked program, so `volatile uint16_t score;` is visible to scripts as
 * "score".
 */
#ifndef SLAPSHOT_MD_H
#define SLAPSHOT_MD_H

#include <stdint.h>

#define MD_VDP_DATA (*(volatile uint16_t*)0xC00000)
#define MD_VDP_CONTROL (*(volatile uint16_t*)0xC00004)
#define MD_VDP_CONTROL32 (*(volatile uint32_t*)0xC00004)
#define MD_PSG (*(volatile uint8_t*)0xC00011)

/* Pad buttons as returned by md_read_pad (set = pressed). */
#define MD_UP     0x0001
#define MD_DOWN   0x0002
#define MD_LEFT   0x0004
#define MD_RIGHT  0x0008
#define MD_A      0x0010
#define MD_B      0x0020
#define MD_C      0x0040
#define MD_START  0x0080

/* VRAM layout set up by md_runtime_init (H40, 64x32 planes). */
#define MD_PLANE_A 0xC000
#define MD_PLANE_B 0xE000
#define MD_WINDOW  0xB000
#define MD_SPRITES 0xF800
#define MD_HSCROLL 0xFC00

/* Frames since start-up (counted by the vertical interrupt). */
extern volatile uint32_t md_frame_count;
/* Called from the vertical / horizontal interrupt when set. */
extern void (*volatile md_vblank_callback)(void);
extern void (*volatile md_hblank_callback)(void);

void md_set_register(uint8_t reg, uint8_t value);
void md_wait_vblank(void);
uint16_t md_read_pad(int port);           /* port 0 or 1 */
void md_set_color(uint16_t index, uint16_t color);       /* index 0-63, color 0000BBB0GGG0RRR0 */
void md_load_tiles(const void* data, uint16_t firstTile, uint16_t count);  /* 32 bytes a tile */
void md_set_tile(uint16_t plane, uint16_t x, uint16_t y, uint16_t attributes);
void md_set_scroll(int16_t planeA, int16_t planeB);     /* horizontal, whole screen */
void md_set_sprite(uint16_t index, int16_t x, int16_t y, uint8_t size, uint16_t attributes, uint8_t link);
void md_psg_write(uint8_t value);
void md_ym_write(uint8_t part, uint8_t reg, uint8_t value);

/* Tile attributes for md_set_tile and md_set_sprite. */
#define MD_TILE(index, palette, priority, flipH, flipV) \
	((uint16_t)(((priority) ? 0x8000 : 0) | ((palette) & 3) << 13 | ((flipV) ? 0x1000 : 0) | ((flipH) ? 0x0800 : 0) | ((index) & 0x7FF)))

#endif
