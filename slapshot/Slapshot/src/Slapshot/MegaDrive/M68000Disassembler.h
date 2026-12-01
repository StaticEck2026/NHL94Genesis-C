#pragma once

#include "Slapshot/Core/Base.h"

#include <cstdint>
#include <functional>
#include <string>

namespace Slapshot::MegaDrive {

	struct M68000Instruction
	{
		// Motorola syntax, lower case, mnemonic padded to eight columns:
		// "move.w  #$1234,(a0)+". Words that are not MC68000 instructions give "dc.w    $XXXX".
		std::string Text;
		// Bytes occupied, including extension words (2 for a "dc.w").
		uint32_t Length = 0;
	};

	// Disassembles the MC68000 instruction at `address`. `readWord` supplies the big-endian word
	// at an even address and is called only for the words the instruction occupies. Branch and
	// PC-relative operands are shown as resolved 24-bit target addresses.
	[[nodiscard]] M68000Instruction DisassembleM68000(const std::function<uint16_t(uint32_t)>& readWord, uint32_t address);

}
