#pragma once

#include "Slapshot/MegaDrive/Assembler/AssemblerCore.h"

#include <string>
#include <string_view>
#include <vector>

namespace Slapshot::MegaDrive {

	// MC68000 instruction encoder (Motorola syntax) on top of the shared assembler front end.
	//
	// Encoding choices that are always made, as asm68k / SNASM68K and vasm do: ADD/SUB/CMP/MOVE with an
	// address register destination become ADDA/SUBA/CMPA/MOVEA; ADD/SUB/CMP/AND/OR/EOR with an immediate
	// source become ADDI/SUBI/CMPI/ANDI/ORI/EORI; CMP (An)+,(An)+ becomes CMPM. Everything else that would
	// change an encoding is an option (see AssemblerOptions) and off unless requested.
	class M68000Encoder : public AssemblerCore
	{
	public:
		explicit M68000Encoder(const AssemblerOptions& options);

	protected:
		bool IsInstruction(std::string_view mnemonic) const override;
		void AssembleInstruction(std::string_view mnemonic, char size, std::string_view operandField) override;
		bool ParseRegisterAlias(std::string_view text, int64_t& value) override;
		bool ParseRegisterListAlias(std::string_view text, int64_t& value) override;

	private:
		enum class OperandKind : uint8_t
		{
			DataRegister, AddressRegister, Indirect, PostIncrement, PreDecrement, Displacement, Index,
			AbsoluteShort, AbsoluteLong, PcDisplacement, PcIndex, Immediate,
			RegisterList, StatusRegister, ConditionCodes, UserStackPointer
		};

		struct Operand
		{
			OperandKind Kind = OperandKind::DataRegister;
			uint8_t Register = 0;
			// 0-7 = D0-D7, 8-15 = A0-A7
			uint8_t IndexRegister = 0;
			bool IndexLong = false;
			// (pc,Xn) without a displacement: Value is an offset from the extension word, not a target address.
			bool RawPcOffset = false;
			uint16_t RegisterMask = 0;
			ExpressionValue Value;
			std::string_view Text;
		};

		enum class Family : uint8_t;
		struct InstructionInfo
		{
			Family Group;
			uint16_t Base;
		};

	private:
		static const InstructionInfo* FindInstruction(std::string_view mnemonic);

		// Operand parsing
		bool ParseOperand(std::string_view text, Operand& operand);
		bool ParseIndirect(std::string_view prefix, const std::vector<std::string_view>& parts, Operand& operand);
		int ParseRegister(std::string_view text) const;
		bool ParseIndexRegister(std::string_view text, uint8_t& indexRegister, bool& indexLong) const;
		bool TryParseRegisterList(std::string_view text, uint16_t& mask) const;

		// Encoding helpers
		bool EncodeEffectiveAddress(const Operand& operand, uint32_t allowedModes, uint32_t immediateSize, uint16_t& field);
		void AppendImmediate(const ExpressionValue& value, uint32_t size);
		void AppendWord(uint16_t word);
		bool RequireOperands(uint32_t count);
		bool ResolveSize(char size, std::string_view allowed, char defaultSize, char& resolved);
		bool RequireKind(const Operand& operand, OperandKind kind, const char* description);
		bool RegisterMaskOf(const Operand& operand, uint16_t& mask) const;

		// Instruction families
		void EncodeMove(char size);
		void EncodeMoveA(char size);
		void EncodeMoveQ(char size);
		void EncodeMoveM(char size);
		void EncodeMoveP(char size);
		void EncodeAddSub(uint16_t base, char size);
		void EncodeAddSubA(uint16_t base, char size);
		void EncodeAddSubI(uint16_t base, char size);
		void EncodeAddSubQ(uint16_t base, char size);
		void EncodeExtended(uint16_t base, char size, bool hasSize);
		void EncodeAndOr(uint16_t base, char size);
		void EncodeEor(char size);
		void EncodeLogicalImmediate(uint16_t base, char size);
		void EncodeCmp(char size);
		void EncodeCmpA(char size);
		void EncodeCmpI(char size);
		void EncodeCmpM(char size);
		void EncodeUnary(uint16_t base, char size);
		void EncodeByteOperand(uint16_t base, char size);
		void EncodeShift(uint16_t typeAndDirection, char size);
		void EncodeBit(uint16_t type, char size);
		void EncodeBranch(uint16_t base, char size);
		void EncodeDbcc(uint16_t base, char size);
		void EncodeControl(uint16_t base, char size);
		void EncodeLea(char size);
		void EncodeMulDiv(uint16_t base, char size);
		void EncodeExg(char size);
		void EncodeRegisterOnly(Family family, uint16_t base, char size);
		void EncodeLink(char size);
		void EncodeStop(char size);
		void EncodeTrap(char size);

	private:
		std::string_view m_Mnemonic;
		std::vector<std::string_view> m_OperandTexts;
		std::vector<std::string_view> m_Parts;
		Operand m_Operand[2];
		uint32_t m_OperandCount = 0;
		uint16_t m_Words[8] = {};
		uint32_t m_WordCount = 0;
	};

}
