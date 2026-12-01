#pragma once

#include "Slapshot/MegaDrive/Assembler/AssemblerCore.h"

#include <string_view>
#include <vector>

namespace Slapshot::MegaDrive {

	// Z80 instruction encoder (Zilog syntax) on top of the shared assembler front end. Covers the documented
	// instruction set and the common undocumented instructions: the IXH/IXL/IYH/IYL registers, SLL (also
	// written SL1 or SLI), IN (C) / IN F,(C), OUT (C),0 and the shift/bit forms that copy the result of an
	// indexed operation to a register (for example "rlc (ix+2),b").
	class Z80Encoder : public AssemblerCore
	{
	public:
		explicit Z80Encoder(const AssemblerOptions& options);

	protected:
		bool IsInstruction(std::string_view mnemonic) const override;
		void AssembleInstruction(std::string_view mnemonic, char size, std::string_view operandField) override;

	private:
		enum class OperandKind : uint8_t
		{
			Register8,           // Code: b0 c1 d2 e3 h4 l5 a7; Prefix set for ixh/ixl/iyh/iyl
			Register16,          // Code: bc0 de1 hl2 sp3 af4; Prefix set for ix/iy (Code 2)
			IndirectRegister16,  // (bc), (de), (sp)
			IndirectHl,          // (hl)
			IndirectIndex,       // (ix+d), (iy+d)
			IndirectAddress,     // (nn)
			IndirectC,           // (c)
			Immediate,
			AfShadow,            // af'
			InterruptVector,     // i
			Refresh,             // r
			Flags                // f, only in the undocumented "in f,(c)"
		};

		struct Operand
		{
			OperandKind Kind = OperandKind::Immediate;
			uint8_t Code = 0;
			uint8_t Prefix = 0;
			bool HasDisplacement = false;
			ExpressionValue Value;
			std::string_view Text;
		};

		enum class Family : uint8_t;
		struct InstructionInfo
		{
			Family Group;
			uint8_t Base;
		};

	private:
		static const InstructionInfo* FindInstruction(std::string_view mnemonic);

		bool ParseOperand(std::string_view text, Operand& operand);
		static int ParseCondition(std::string_view text);
		static bool IsByteOperand(const Operand& operand);
		static bool IsRegisterA(const Operand& operand);

		void Byte(uint8_t value);
		void Byte8(const ExpressionValue& value);
		void Word16(const ExpressionValue& value);
		void Displacement(const Operand& operand);
		void Relative(const ExpressionValue& target);
		// Prefix, opcode and displacement of an instruction with one register-or-memory operand.
		void ByteOperandOpcode(const Operand& operand, uint8_t opcode);
		bool Fail(std::string message);
		bool RequireOperands(uint32_t minimum, uint32_t maximum);

		bool EncodeLoad();
		bool EncodeArithmetic(uint8_t operation);
		bool EncodeIncrement(uint8_t isDecrement);
		bool EncodeRotate(uint8_t operation);
		bool EncodeBit(uint8_t base);
		bool EncodeJump();
		bool EncodeRelativeJump(bool isDjnz);
		bool EncodeCall();
		bool EncodeReturn();
		bool EncodeRestart();
		bool EncodeStack(uint8_t base);
		bool EncodeExchange();
		bool EncodeInput();
		bool EncodeOutput();
		bool EncodeInterruptMode();

	private:
		std::string_view m_Mnemonic;
		std::vector<std::string_view> m_OperandTexts;
		Operand m_Operand[3];
		uint32_t m_OperandCount = 0;
		std::vector<uint8_t> m_Bytes;
	};

}
