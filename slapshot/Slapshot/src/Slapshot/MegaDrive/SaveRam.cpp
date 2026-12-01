#include "Slapshot/MegaDrive/SaveRam.h"

#include "Slapshot/Core/FileSystem.h"

#include <algorithm>

namespace Slapshot::MegaDrive {

	SaveRam::SaveRam(uint32_t baseAddress, uint32_t sizeBytes, Lanes lanes)
		: m_Base(baseAddress), m_Lanes(lanes), m_Data(sizeBytes, 0xFF)
	{
	}

	uint32_t SaveRam::GetWindowSize() const
	{
		return m_Lanes == Lanes::Both ? static_cast<uint32_t>(m_Data.size()) : static_cast<uint32_t>(m_Data.size()) * 2;
	}

	bool SaveRam::Contains(uint32_t address) const
	{
		return address >= m_Base && address - m_Base < GetWindowSize();
	}

	int64_t SaveRam::GetIndex(uint32_t offset) const
	{
		if (offset >= GetWindowSize())
			return -1;
		// Signed throughout: a mixed signed/unsigned conditional would turn -1 into 2^32 - 1.
		const int64_t index = static_cast<int64_t>(offset);
		switch (m_Lanes)
		{
			case Lanes::OddBytes:  return (index & 1) ? index >> 1 : int64_t{ -1 };
			case Lanes::EvenBytes: return (index & 1) ? int64_t{ -1 } : index >> 1;
			case Lanes::Both:      return index;
		}
		return -1;
	}

	uint8_t SaveRam::Read8(uint32_t offset) const
	{
		int64_t index = GetIndex(offset);
		// An unconnected lane floats high.
		return index >= 0 ? m_Data[static_cast<size_t>(index)] : 0xFF;
	}

	void SaveRam::Write8(uint32_t offset, uint8_t value)
	{
		int64_t index = GetIndex(offset);
		if (index < 0 || m_Data[static_cast<size_t>(index)] == value)
			return;
		m_Data[static_cast<size_t>(index)] = value;
		m_Dirty = true;
	}

	void SaveRam::SetData(std::span<const uint8_t> data)
	{
		std::fill(m_Data.begin(), m_Data.end(), 0xFF);
		std::copy_n(data.begin(), std::min(data.size(), m_Data.size()), m_Data.begin());
		m_Dirty = false;
	}

	void SaveRam::Clear()
	{
		std::fill(m_Data.begin(), m_Data.end(), 0xFF);
		m_Dirty = true;
	}

	bool SaveRam::LoadFromFile(const std::filesystem::path& path)
	{
		auto data = FileSystem::ReadBinary(path);
		if (!data)
			return false;
		SetData(*data);
		return true;
	}

	bool SaveRam::SaveToFile(const std::filesystem::path& path)
	{
		if (!m_Dirty)
			return true;
		if (!FileSystem::WriteBinary(path, m_Data))
			return false;
		m_Dirty = false;
		return true;
	}

}
