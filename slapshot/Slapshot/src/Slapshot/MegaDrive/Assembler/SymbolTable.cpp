#include "Slapshot/MegaDrive/Assembler/SymbolTable.h"

#include <algorithm>

namespace Slapshot::MegaDrive {

	void SymbolTable::Clear()
	{
		m_Entries.clear();
		m_Pass = 0;
	}

	void SymbolTable::BeginPass(uint32_t pass)
	{
		for (auto& [key, entry] : m_Entries)
		{
			entry.PreviousValue = entry.Value;
			entry.HadPreviousValue = entry.PassDefined != 0 && entry.PassDefined == m_Pass;
		}
		m_Pass = pass;
	}

	DefineResult SymbolTable::Define(const std::string& key, std::string_view name, int64_t value, SymbolKind kind)
	{
		auto [iterator, inserted] = m_Entries.try_emplace(key);
		SymbolEntry& entry = iterator->second;
		DefineResult result = DefineResult::Defined;
		if (!inserted && entry.PassDefined == m_Pass)
		{
			bool bothVariables = entry.Kind == SymbolKind::Variable && kind == SymbolKind::Variable;
			bool identical = entry.Kind == kind && entry.Value == value && kind != SymbolKind::Label;
			if (!bothVariables && !identical)
				return DefineResult::Duplicate;
			result = DefineResult::Redefined;
		}
		entry.Name = name;
		entry.Value = value;
		entry.Kind = kind;
		entry.PassDefined = m_Pass;
		return result;
	}

	const SymbolEntry* SymbolTable::Find(std::string_view key) const
	{
		auto iterator = m_Entries.find(key);
		return iterator == m_Entries.end() ? nullptr : &iterator->second;
	}

	bool SymbolTable::IsDefinedThisPass(std::string_view key) const
	{
		const SymbolEntry* entry = Find(key);
		return entry != nullptr && entry->PassDefined == m_Pass;
	}

	bool SymbolTable::ChangedSincePreviousPass() const
	{
		for (const auto& [key, entry] : m_Entries)
		{
			bool definedNow = entry.PassDefined == m_Pass;
			if (definedNow != entry.HadPreviousValue)
				return true;
			if (definedNow && entry.Value != entry.PreviousValue)
				return true;
		}
		return false;
	}

	std::vector<const SymbolEntry*> SymbolTable::DefinedThisPass() const
	{
		std::vector<const SymbolEntry*> result;
		result.reserve(m_Entries.size());
		for (const auto& [key, entry] : m_Entries)
		{
			if (entry.PassDefined == m_Pass)
				result.push_back(&entry);
		}
		std::sort(result.begin(), result.end(), [](const SymbolEntry* a, const SymbolEntry* b)
		{
			if (a->Value != b->Value)
				return a->Value < b->Value;
			return a->Name < b->Name;
		});
		return result;
	}

}
