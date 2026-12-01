#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/MegaDrive/ControllerPorts.h"
#include "Slapshot/MegaDrive/SaveRam.h"
#include "Slapshot/MegaDrive/SoundSystem.h"
#include "Slapshot/MegaDrive/Vdp.h"

#include <span>
#include <string>
#include <vector>

namespace Slapshot::MegaDrive {

	enum class ConsoleKind : uint8_t
	{
		// A cartridge image running on the emulated 68000 and Z80.
		Emulated = 0,
		// A C program compiled for the host CPU that drives the emulated hardware (HostedProgram.h).
		Hosted
	};

	struct Timing
	{
		uint32_t MasterClock;
		uint32_t LinesPerFrame;
		uint32_t FrameClocks;
		double FramesPerSecond;

		static Timing For(VideoStandard standard);
	};

	// One Mega Drive: the hardware every kind of program shares, and a way to run frames.
	class Console
	{
	public:
		explicit Console(VideoStandard standard);
		virtual ~Console() = default;

		Console(const Console&) = delete;
		Console& operator=(const Console&) = delete;

		virtual ConsoleKind GetKind() const = 0;

		// Power cycle: the program starts again from the beginning.
		virtual void Reset() = 0;
		// Runs one video frame. Does nothing once the console has failed.
		virtual void RunFrame() = 0;

		bool HasFailed() const { return !m_Error.empty(); }
		const std::string& GetError() const { return m_Error; }

		// 68000 work RAM ($FF0000-$FFFFFF) by offset, in the console's byte order. Big-endian
		// helpers are built on these for sharing values with scripts.
		virtual uint8_t ReadWorkRam(uint32_t offset) const = 0;
		virtual void WriteWorkRam(uint32_t offset, uint8_t value) = 0;
		uint16_t ReadWorkRam16(uint32_t offset) const;
		uint32_t ReadWorkRam32(uint32_t offset) const;
		void WriteWorkRam16(uint32_t offset, uint16_t value);
		void WriteWorkRam32(uint32_t offset, uint32_t value);

		Vdp& GetVdp() { return m_Vdp; }
		const Vdp& GetVdp() const { return m_Vdp; }
		ControllerPorts& GetControllers() { return m_Controllers; }
		SoundSystem& GetSound() { return m_Sound; }
		const SoundSystem& GetSound() const { return m_Sound; }
		SaveRam& GetSaveRam() { return m_SaveRam; }

		VideoStandard GetVideoStandard() const { return m_Standard; }
		const Timing& GetTiming() const { return m_Timing; }
		uint64_t GetFrameCount() const { return m_FrameCount; }

		// The latest complete picture as tightly packed RGBA8 rows (display width x height).
		void CopyFramebuffer(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) const;
	protected:
		void Fail(const std::string& message);
		void ClearError() { m_Error.clear(); }
	protected:
		VideoStandard m_Standard;
		Timing m_Timing;
		Vdp m_Vdp;
		ControllerPorts m_Controllers;
		SoundSystem m_Sound;
		SaveRam m_SaveRam;
		uint64_t m_FrameCount = 0;
	private:
		std::string m_Error;
	};

}
