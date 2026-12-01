/*
 * NHL '94 as a Slapshot hosted program: the game's C port (src/ of this repository, with the
 * cartridge's own behaviour from native/vanilla/mods.c) running against Slapshot's emulated
 * VDP, sound chips, pads and save RAM through the game's hardware layer (src/hal.h).
 *
 * The timing of the Z80 sound relay follows the game's native host (native/hal_native.c): the
 * game's own code has no clock, so each access it makes to the Z80's bus or the PSG counts as a
 * few 68000 cycles, and the relay runs on to that time; the rest of each frame's sound is made
 * at the frame's end. Lockstep, netplay, save states and the other host extras are not part of
 * this host.
 */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "hal.h"
#include "mem.h"
#include "rom.h"
#include "rosters.h"
#include "rules.h"
#include "z80.h"

#include "NHL94Program.h"
#include "Slapshot/MegaDrive/HostedProgram.h"

/* A 68000 byte access through the Z80's bus with its instruction, and a write to the PSG, in master
 * clocks (as native/hal_native.c counts them). */
#define BUS_ACCESS 56
#define PORT_ACCESS 28

static const SlapshotHost* host;
static jmp_buf exit_point;
static uint64_t frame_base;             /* the relay's master clock at this frame's start */
static uint32_t t68k;                   /* master clocks the game has spent in this frame */
static uint16_t sr = 0x2700;            /* the 68000's status register: its interrupt mask */

/* Stops the program: back to Run(), which returns to the host. */
static void stop(void)
{
	longjmp(exit_point, 1);
}

static void fail(const char* message)
{
	host->ReportError(host->Context, message);
	stop();
}

/* ---- the Z80 relay's time -------------------------------------------------------------- */

static void relay_to(uint64_t when)
{
	while (when > z80.now) {
		uint64_t step = when - z80.now > (1u << 30) ? (1u << 30) : when - z80.now;
		z80_relay_run((uint32_t)step);
	}
}

static void relay_now(void)
{
	relay_to(frame_base + t68k);
}

static uint32_t relay_time(void)
{
	return z80.zc > frame_base ? (uint32_t)(z80.zc - frame_base) : 0;
}

void z80_ym_port(int port, uint8_t value)
{
	host->YmWrite(host->Context, relay_time(), (uint8_t)port, value);
}

void z80_ym_reset(void)
{
	host->YmReset(host->Context, z80.now > frame_base ? (uint32_t)(z80.now - frame_base) : 0);
}

/* ---- hal.h ------------------------------------------------------------------------------ */

uint8_t vdp_hv8(void) { return (uint8_t)(host->VdpReadHVCounter(host->Context) >> 8); }
uint16_t vdp_hv16(void) { return host->VdpReadHVCounter(host->Context); }
uint16_t vdp_status(void) { return host->VdpReadStatus(host->Context); }
uint16_t vdp_read(void) { return host->VdpReadData(host->Context); }
void vdp_ctrl(uint32_t v) { host->VdpWriteControl(host->Context, (uint16_t)(v >> 16)); host->VdpWriteControl(host->Context, (uint16_t)v); }
void vdp_ctrl16(uint16_t v) { host->VdpWriteControl(host->Context, v); }
void vdp_data(uint16_t v) { host->VdpWriteData(host->Context, v); }
void vdp_data32(uint32_t v) { host->VdpWriteData(host->Context, (uint16_t)(v >> 16)); host->VdpWriteData(host->Context, (uint16_t)v); }

void psg_write(uint8_t v)
{
	t68k += PORT_ACCESS;
	host->PsgWrite(host->Context, t68k, v);
}

/* The bus is granted at once (the relay is caught up first, as the 68000 would wait for it). */
void z80_busreq(uint16_t v) { t68k += BUS_ACCESS; relay_now(); z80_relay_busreq(v); }
uint8_t z80_busack(void) { t68k += BUS_ACCESS; relay_now(); return 0; }
void z80_reset(uint16_t v) { t68k += BUS_ACCESS; relay_now(); z80_relay_reset(v); }
uint8_t z80_ram_read8(uint16_t off) { t68k += BUS_ACCESS; relay_now(); return z80_ram[off & 0x1FFF]; }
void z80_ram_write8(uint16_t off, uint8_t v) { t68k += BUS_ACCESS; relay_now(); z80_ram[off & 0x1FFF] = v; }

uint8_t pad_read(uint32_t port) { return host->IoRead(host->Context, port); }
void pad_write(uint32_t port, uint8_t v) { host->IoWrite(host->Context, port, v); }

static uint16_t io16(uint32_t addr)
{
	uint8_t b = host->IoRead(host->Context, addr | 1);
	return (uint16_t)(b << 8 | b);
}
uint16_t io_read16(uint32_t addr) { return io16(addr); }
uint32_t io_read32(uint32_t addr) { return (uint32_t)io16(addr) << 16 | io16(addr + 2); }
void tmss_write(uint32_t v) { (void)v; }                 /* (the VDP is always unlocked) */

/* save RAM: the bytes on the odd addresses */
uint8_t sram_read8(uint32_t off) { return host->SramRead(host->Context, off | 1); }
void sram_write16(uint32_t off, uint16_t v) { host->SramWrite(host->Context, off | 1, (uint8_t)v); }

/* The vertical interrupt is taken at the game's waits, which never run masked. */
uint16_t cpu_get_sr(void) { return sr; }
void cpu_set_sr(uint16_t v) { sr = v; }

void hal_wait_vblank(void)
{
	relay_to(frame_base + host->FrameClocks);             /* the rest of the frame's sound */
	if (host->EndFrame(host->Context))
		stop();
	frame_base += host->FrameClocks;
	t68k = 0;
	z80_relay_frame();                                    /* (the YM2612's busy grid) */
	if (host->VdpGetRegister(host->Context, 1) & 0x20)    /* the vertical interrupt */
		call68k(g.VBint);
}

/* ---- ROM access (in place of src/rom.c, which loads the file itself) ------------------- */

const uint8_t *rom_cart, *rom_art;
uint32_t rom_limit = ROM_SIZE;

int rom_load(const char* path)
{
	(void)path;
	return 0;                                             /* (the host supplies the ROM) */
}

void rom_bad_address(uint32_t addr)
{
	char message[96];
	snprintf(message, sizeof message, "the game read ROM address $%06X, past the cartridge", (unsigned)addr);
	fail(message);
	for (;;) {}                                          /* (not reached: fail() does not return) */
}

uint32_t rom_find(uint32_t from, uint32_t to, const void* bytes, unsigned n)
{
	for (uint32_t a = from; a + n <= to; a++)
		if (memcmp(rom_ptr(a), bytes, n) == 0) return a;
	return 0;
}

/* The routine table does not know an address the game jumped through: a bug in the port. */
void call68k_missing(uint32_t addr)
{
	char message[64];
	snprintf(message, sizeof message, "the game called routine $%06X, which is not ported", (unsigned)addr);
	fail(message);
}

/* ---- customizations the cartridge does not have ---------------------------------------- */

/* mods/pclines.c: NHL 95 PC's four forward lines. native/vanilla/mods.c has no stand-in for it;
 * src/setup.c calls it only with RULE_PCLINES on, and this host plays by the Classic rules. */
void pclines_distinct(struct Team *tm)
{
	(void)tm;
}

/* ---- the program ------------------------------------------------------------------------ */

static void run(const SlapshotHost* h)
{
	host = h;
	rom_cart = h->Rom;
	rom_art = NULL;
	rom_limit = ROM_SIZE;

	/* power on, as a new process has it (native/hal_native.c: native_power_on), with the
	 * cartridge's rules and teams (native/vanilla/stubs.c) */
	memcpy(rules, rule_classic, sizeof rules);
	rosters_retail();
	sr = 0x2700;
	frame_base = 0;
	t68k = 0;
	elapsed = 0;
	assign_d2 = ASSIGN_D2_START;
	le_player = le_attr = 0;
	z80_relay_power_on();

	if (setjmp(exit_point) == 0)
		run68k(Start);
	host = NULL;
}

static uint8_t read_work_ram(uint32_t offset) { return r8(ram_at(RAM_BASE + (offset & 0xFFFF)), 0); }
static void write_work_ram(uint32_t offset, uint8_t value) { w8(ram_at(RAM_BASE + (offset & 0xFFFF)), 0, value); }

static const SlapshotHostedProgram program = {
	.Name = "nhl94",
	.Title = "NHL '94",
	.RomSize = ROM_SIZE,
	.RomSha1 = "7b1489ab501258133bf03e5f0892b77d04312580",
	.Run = run,
	.ReadWorkRam = read_work_ram,
	.WriteWorkRam = write_work_ram,
};

const SlapshotHostedProgram* SlapshotNHL94Program(void)
{
	return &program;
}
