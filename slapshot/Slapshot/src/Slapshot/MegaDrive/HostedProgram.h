#pragma once

/*
 * The C interface between Slapshot and a hosted Mega Drive program: game code written in C that
 * runs natively on the host CPU (not on the emulated 68000) and drives the console's hardware -
 * VDP, sound chips, I/O and save RAM - through these functions. NHL '94's C port is one such
 * program. This header is plain C so that programs can be compiled as C.
 *
 * Contract:
 *  - Run() executes the program from power on. Every frame the program calls Host->EndFrame()
 *    once (from its "wait for vertical blank"). When EndFrame() returns non-zero the program must
 *    stop: Run() returns as soon as possible without touching the host again.
 *  - Times passed to PsgWrite, YmWrite and YmReset are master clocks since the start of the
 *    current frame and must not decrease within a frame.
 *  - All host functions are called on the thread that called Run().
 *  - A program keeps its state in globals, so only one instance of a program runs at a time.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SlapshotHost
{
	void* Context;

	/* VDP ports ($C00000 data, $C00004 control, $C00008 HV counter) and register read-back */
	void (*VdpWriteControl)(void* context, uint16_t value);
	void (*VdpWriteData)(void* context, uint16_t value);
	uint16_t (*VdpReadData)(void* context);
	uint16_t (*VdpReadStatus)(void* context);
	uint16_t (*VdpReadHVCounter)(void* context);
	uint8_t (*VdpGetRegister)(void* context, uint32_t index);

	/* Sound chips */
	void (*PsgWrite)(void* context, uint32_t time, uint8_t value);
	/* port 0/1: part I address/data, 2/3: part II address/data */
	void (*YmWrite)(void* context, uint32_t time, uint8_t port, uint8_t value);
	void (*YmReset)(void* context, uint32_t time);

	/* The I/O chip, $A10000-$A1001F, byte access */
	uint8_t (*IoRead)(void* context, uint32_t address);
	void (*IoWrite)(void* context, uint32_t address, uint8_t value);

	/* Save RAM by offset from its base ($200000) */
	uint8_t (*SramRead)(void* context, uint32_t offset);
	void (*SramWrite)(void* context, uint32_t offset, uint8_t value);

	/* The end of a frame: the host shows the picture, finishes the frame's sound and returns
	 * when the next frame starts. Non-zero means stop. */
	int (*EndFrame)(void* context);
	/* Reports a fatal error in the program (shown to the user); the program then stops. */
	void (*ReportError)(void* context, const char* message);

	/* Master clocks in one frame (896,040 for NTSC). */
	uint32_t FrameClocks;

	/* The cartridge ROM the user supplied, or NULL when the program needs none. */
	const uint8_t* Rom;
	uint32_t RomSize;
} SlapshotHost;

typedef struct SlapshotHostedProgram
{
	/* Identifier used by module files, e.g. "nhl94". */
	const char* Name;
	const char* Title;
	/* The ROM the program needs: its exact size and lower-case SHA-1, or 0 / NULL for none. */
	uint32_t RomSize;
	const char* RomSha1;

	/* Runs from power on until the host says stop (see the contract above). */
	void (*Run)(const SlapshotHost* host);

	/* 68000 work RAM ($FF0000-$FFFFFF) as the console would hold it, by offset 0-$FFFF. Used for
	 * debugging and for sharing state with scripts. May be called only between frames. */
	uint8_t (*ReadWorkRam)(uint32_t offset);
	void (*WriteWorkRam)(uint32_t offset, uint8_t value);
} SlapshotHostedProgram;

#ifdef __cplusplus
}
#endif
