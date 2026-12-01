#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace Slapshot::MegaDrive {

	// Battery-backed cartridge RAM. Most cartridges wire an 8-bit chip to the odd bytes of the
	// 68000 bus, so a 16 KB address window holds 8 KB of storage.
	class SaveRam
	{
	public:
		enum class Lanes : uint8_t
		{
			OddBytes = 0,
			EvenBytes,
			Both
		};

		SaveRam(uint32_t baseAddress = 0x200000, uint32_t sizeBytes = 0x2000, Lanes lanes = Lanes::OddBytes);

		uint32_t GetBaseAddress() const { return m_Base; }
		// Bytes of address space the RAM occupies on the 68000 bus.
		uint32_t GetWindowSize() const;
		bool Contains(uint32_t address) const;

		// `offset` is relative to the base address.
		uint8_t Read8(uint32_t offset) const;
		void Write8(uint32_t offset, uint8_t value);

		std::span<const uint8_t> GetData() const { return m_Data; }
		// Fills from `data`; missing bytes are set to 0xFF (erased).
		void SetData(std::span<const uint8_t> data);
		void Clear();
		bool IsDirty() const { return m_Dirty; }

		[[nodiscard]] bool LoadFromFile(const std::filesystem::path& path);
		// Writes only when changed since the last load or save; returns false on an I/O error.
		[[nodiscard]] bool SaveToFile(const std::filesystem::path& path);
	private:
		// The storage byte for an offset, or -1 when the offset hits an unconnected lane.
		int64_t GetIndex(uint32_t offset) const;
	private:
		uint32_t m_Base;
		Lanes m_Lanes;
		std::vector<uint8_t> m_Data;
		bool m_Dirty = false;
	};

}
