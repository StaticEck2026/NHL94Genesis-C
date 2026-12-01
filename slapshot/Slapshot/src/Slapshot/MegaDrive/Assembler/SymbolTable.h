#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Slapshot::MegaDrive {

	enum class SymbolKind : uint8_t
	{
		Label,          // address label
		Equate,         // equ, rs: one value per pass
		Variable,       // set, =: may be redefined
		Register,       // equr: Value is 0-7 for D0-D7, 8-15 for A0-A7
		RegisterList    // reg: Value is the MOVEM mask (bit 0 = D0 ... bit 15 = A7)
	};

	struct SymbolEntry
	{
		std::string Name;
		int64_t Value = 0;
		SymbolKind Kind = SymbolKind::Label;
		// Pass in which Value was last assigned; 0 means never.
		uint32_t PassDefined = 0;
		// Value at the end of the previous pass, used to decide whether another pass is needed.
		int64_t PreviousValue = 0;
		bool HadPreviousValue = false;
	};

	enum class DefineResult : uint8_t
	{
		Defined, Redefined, Duplicate
	};

	// Symbol storage for the multi-pass assembler. Entries survive from pass to pass so that a forward
	// reference can use the value the symbol had at the end of the previous pass.
	class SymbolTable
	{
	public:
		void Clear();
		// Call before each pass, with the number of the pass that is about to start (1-based).
		void BeginPass(uint32_t pass);

		// Defines key in the current pass. A second definition in the same pass is a Duplicate unless both
		// are Variables, or the kind and value are identical (Redefined).
		DefineResult Define(const std::string& key, std::string_view name, int64_t value, SymbolKind kind);

		const SymbolEntry* Find(std::string_view key) const;
		bool IsDefinedThisPass(std::string_view key) const;

		// True when the set of symbols defined in the current pass, or any of their values, differs from the
		// previous pass.
		bool ChangedSincePreviousPass() const;

		// Symbols defined in the current pass, sorted by value and then by name.
		std::vector<const SymbolEntry*> DefinedThisPass() const;

	private:
		struct StringHash
		{
			using is_transparent = void;
			size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
		};

		std::unordered_map<std::string, SymbolEntry, StringHash, std::equal_to<>> m_Entries;
		uint32_t m_Pass = 0;
	};

}
