/* Slapshot Mega Drive C runtime (see slapshot_md.h). Built with -m68000 for the 68000 itself. */
#include "slapshot_md.h"

volatile uint32_t md_frame_count;
void (*volatile md_vblank_callback)(void);
void (*volatile md_hblank_callback)(void);

static void vram_write_address(uint16_t address)
{
	MD_VDP_CONTROL32 = 0x40000000u | ((uint32_t)(address & 0x3FFF) << 16) | (address >> 14);
}

void md_set_register(uint8_t reg, uint8_t value)
{
	MD_VDP_CONTROL = (uint16_t)(0x8000 | (reg << 8) | value);
}

void md_runtime_init(void)
{
	static const uint8_t registers[] = {
		0x04, /* 0: no H interrupt */
		0x74, /* 1: display on, V interrupt on, DMA on, mode 5 */
		MD_PLANE_A >> 10, MD_WINDOW >> 10, MD_PLANE_B >> 13, MD_SPRITES >> 9, 0x00,
		0x00, /* 7: backdrop palette 0 colour 0 */
		0x00, 0x00,
		0xFF, /* 10: H interrupt counter */
		0x00, /* 11: full-screen scrolling */
		0x81, /* 12: H40 */
		MD_HSCROLL >> 10, 0x00,
		0x02, /* 15: auto-increment 2 */
		0x01, /* 16: 64x32 planes */
		0x00, 0x00
	};
	for (uint8_t i = 0; i < sizeof registers; i++)
		md_set_register(i, registers[i]);

	/* Silence the PSG. */
	for (uint8_t channel = 0; channel < 4; channel++)
		md_psg_write((uint8_t)(0x9F | channel << 5));

	/* Pads: TH as an output on both ports. */
	*(volatile uint8_t*)0xA10009 = 0x40;
	*(volatile uint8_t*)0xA1000B = 0x40;
	*(volatile uint8_t*)0xA10003 = 0x40;
	*(volatile uint8_t*)0xA10005 = 0x40;

	__asm__ volatile("move.w #0x2000, %sr");
}

void md_runtime_vint(void)
{
	md_frame_count++;
	if (md_vblank_callback)
		md_vblank_callback();
}

void md_runtime_hint(void)
{
	if (md_hblank_callback)
		md_hblank_callback();
}

void md_wait_vblank(void)
{
	uint32_t frame = md_frame_count;
	while (md_frame_count == frame)
	{
	}
}

uint16_t md_read_pad(int port)
{
	volatile uint8_t* data = (volatile uint8_t*)(port ? 0xA10005 : 0xA10003);
	*data = 0x00;
	__asm__ volatile("nop\n\tnop");
	uint8_t low = *data;
	*data = 0x40;
	__asm__ volatile("nop\n\tnop");
	uint8_t high = *data;

	uint16_t buttons = (uint16_t)(~high & 0x0F);                  /* up, down, left, right */
	if (!(high & 0x10)) buttons |= MD_B;
	if (!(high & 0x20)) buttons |= MD_C;
	if (!(low & 0x10)) buttons |= MD_A;
	if (!(low & 0x20)) buttons |= MD_START;
	return buttons;
}

void md_set_color(uint16_t index, uint16_t color)
{
	MD_VDP_CONTROL32 = 0xC0000000u | ((uint32_t)((index & 63) * 2) << 16);
	MD_VDP_DATA = color;
}

void md_load_tiles(const void* data, uint16_t firstTile, uint16_t count)
{
	const uint16_t* words = (const uint16_t*)data;
	vram_write_address((uint16_t)(firstTile * 32));
	for (uint32_t i = 0; i < (uint32_t)count * 16; i++)
		MD_VDP_DATA = words[i];
}

void md_set_tile(uint16_t plane, uint16_t x, uint16_t y, uint16_t attributes)
{
	vram_write_address((uint16_t)(plane + ((y & 31) * 64 + (x & 63)) * 2));
	MD_VDP_DATA = attributes;
}

void md_set_scroll(int16_t planeA, int16_t planeB)
{
	vram_write_address(MD_HSCROLL);
	MD_VDP_DATA = (uint16_t)planeA;
	MD_VDP_DATA = (uint16_t)planeB;
}

void md_set_sprite(uint16_t index, int16_t x, int16_t y, uint8_t size, uint16_t attributes, uint8_t link)
{
	vram_write_address((uint16_t)(MD_SPRITES + index * 8));
	MD_VDP_DATA = (uint16_t)(y + 128);
	MD_VDP_DATA = (uint16_t)((size & 0x0F) << 8 | (link & 0x7F));
	MD_VDP_DATA = attributes;
	MD_VDP_DATA = (uint16_t)(x + 128);
}

void md_psg_write(uint8_t value)
{
	MD_PSG = value;
}

void md_ym_write(uint8_t part, uint8_t reg, uint8_t value)
{
	volatile uint8_t* ym = (volatile uint8_t*)(0xA04000 + (part ? 2 : 0));
	*(volatile uint16_t*)0xA11100 = 0x0100;                      /* take the Z80's bus */
	while (*(volatile uint16_t*)0xA11100 & 0x0100)
	{
	}
	ym[0] = reg;
	ym[1] = value;
	*(volatile uint16_t*)0xA11100 = 0x0000;
}

/* ---- 68000 versions of GCC's 32-bit arithmetic helpers -------------------------------------
 * The 68000 has 16 x 16 multiply and 32 / 16 divide only. These are written with shifts and adds
 * so they never call themselves. */

uint32_t __mulsi3(uint32_t a, uint32_t b)
{
	uint32_t result = 0;
	while (b)
	{
		if (b & 1)
			result += a;
		a <<= 1;
		b >>= 1;
	}
	return result;
}

static uint32_t udivmod(uint32_t numerator, uint32_t denominator, uint32_t* remainder)
{
	uint32_t quotient = 0, rest = 0;
	if (denominator == 0)
	{
		*remainder = numerator;
		return 0xFFFFFFFFu;
	}
	for (int bit = 31; bit >= 0; bit--)
	{
		rest = (rest << 1) | ((numerator >> bit) & 1);
		if (rest >= denominator)
		{
			rest -= denominator;
			quotient |= 1u << bit;
		}
	}
	*remainder = rest;
	return quotient;
}

uint32_t __udivsi3(uint32_t a, uint32_t b) { uint32_t r; return udivmod(a, b, &r); }
uint32_t __umodsi3(uint32_t a, uint32_t b) { uint32_t r; udivmod(a, b, &r); return r; }

int32_t __divsi3(int32_t a, int32_t b)
{
	uint32_t r;
	uint32_t q = udivmod(a < 0 ? 0u - (uint32_t)a : (uint32_t)a, b < 0 ? 0u - (uint32_t)b : (uint32_t)b, &r);
	return (a < 0) != (b < 0) ? (int32_t)(0u - q) : (int32_t)q;
}

int32_t __modsi3(int32_t a, int32_t b)
{
	uint32_t r;
	udivmod(a < 0 ? 0u - (uint32_t)a : (uint32_t)a, b < 0 ? 0u - (uint32_t)b : (uint32_t)b, &r);
	return a < 0 ? (int32_t)(0u - r) : (int32_t)r;
}
