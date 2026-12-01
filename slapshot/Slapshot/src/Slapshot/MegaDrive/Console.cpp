#include "Slapshot/MegaDrive/Console.h"

#include <cstring>

namespace Slapshot::MegaDrive {

	Timing Timing::For(VideoStandard standard)
	{
		if (standard == VideoStandard::PAL)
			return { 53203424, 313, 313 * Vdp::MasterClocksPerLine, 53203424.0 / (313.0 * Vdp::MasterClocksPerLine) };
		return { 53693175, 262, 262 * Vdp::MasterClocksPerLine, 53693175.0 / (262.0 * Vdp::MasterClocksPerLine) };
	}

	Console::Console(VideoStandard standard)
		: m_Standard(standard), m_Timing(Timing::For(standard)), m_Sound(m_Timing.MasterClock)
	{
		m_Vdp.SetVideoStandard(standard);
		m_Controllers.SetRegion(true, standard == VideoStandard::PAL);
	}

	uint16_t Console::ReadWorkRam16(uint32_t offset) const
	{
		return static_cast<uint16_t>(ReadWorkRam(offset & 0xFFFF) << 8 | ReadWorkRam((offset + 1) & 0xFFFF));
	}

	uint32_t Console::ReadWorkRam32(uint32_t offset) const
	{
		return static_cast<uint32_t>(ReadWorkRam16(offset)) << 16 | ReadWorkRam16(offset + 2);
	}

	void Console::WriteWorkRam16(uint32_t offset, uint16_t value)
	{
		WriteWorkRam(offset & 0xFFFF, static_cast<uint8_t>(value >> 8));
		WriteWorkRam((offset + 1) & 0xFFFF, static_cast<uint8_t>(value));
	}

	void Console::WriteWorkRam32(uint32_t offset, uint32_t value)
	{
		WriteWorkRam16(offset, static_cast<uint16_t>(value >> 16));
		WriteWorkRam16(offset + 2, static_cast<uint16_t>(value));
	}

	void Console::CopyFramebuffer(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) const
	{
		width = m_Vdp.GetDisplayWidth();
		height = m_Vdp.GetDisplayHeight();
		rgba.resize(static_cast<size_t>(width) * height * 4);
		const uint32_t* source = m_Vdp.GetFramebuffer();
		for (uint32_t y = 0; y < height; y++)
			std::memcpy(&rgba[static_cast<size_t>(y) * width * 4], source + static_cast<size_t>(y) * Vdp::MaxWidth, static_cast<size_t>(width) * 4);
	}

	void Console::Fail(const std::string& message)
	{
		if (m_Error.empty())
		{
			m_Error = message;
			SS_CORE_ERROR("Mega Drive: {}", message);
		}
	}

}
