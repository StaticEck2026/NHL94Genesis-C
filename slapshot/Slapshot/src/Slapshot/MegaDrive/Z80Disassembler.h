#pragma once

#include "Slapshot/Core/Base.h"

#include <cstdint>
#include <functional>
#include <string>

namespace Slapshot::MegaDrive {

	struct Z80Instruction
	{
		// Zilog syntax in lower case with $-prefixed hexadecimal, e.g. "ld a,(ix+$05)".
		std::string Text;
		// Number of bytes the instruction occupies (1 to 4).
		uint32_t Length = 0;
	};

	// Disassembles the instruction at `address`, reading code through `readByte` (addresses wrap
	// at 64 KiB). Relative branches show their absolute target. Undocumented instructions use the
	// customary names: sll, ixh/ixl/iyh/iyl, "in (c)", "out (c),0", and "rlc (ix+$05),b" for the
	// DDCB forms that also store their result in a register. Bytes that are not an instruction on
	// their own are shown as data: an ED opcode without function as "db $ed,$xx", and a DD/FD
	// prefix that is followed by another prefix as "db $dd" / "db $fd" (length 1).
	Z80Instruction DisassembleZ80(const std::function<uint8_t(uint16_t)>& readByte, uint16_t address);

}
