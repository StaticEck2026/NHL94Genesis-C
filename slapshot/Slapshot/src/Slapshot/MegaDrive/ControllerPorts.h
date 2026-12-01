#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace Slapshot::MegaDrive {

	// Buttons of a Mega Drive pad, as a bit mask (set = pressed).
	namespace PadButton {

		enum : uint16_t
		{
			Up = 1 << 0, Down = 1 << 1, Left = 1 << 2, Right = 1 << 3,
			A = 1 << 4, B = 1 << 5, C = 1 << 6, Start = 1 << 7,
			X = 1 << 8, Y = 1 << 9, Z = 1 << 10, Mode = 1 << 11
		};

	}

	enum class PortDevice : uint8_t
	{
		None = 0,
		ThreeButton,
		SixButton,
		// EA's 4 Way Play adaptor. It plugs into both ports; set it on port 1 and port 2 becomes
		// its select line. Players 1-4 are its four pads.
		EA4WayPlay
	};

	// The I/O chip at $A10000-$A1001F: the version register and the three controller ports
	// (data, control and serial registers), with the devices plugged into them.
	//
	// Timing: a 6-button pad resets its TH sequence when TH has not changed for about 1.5 ms.
	// Call AdvanceTime with elapsed master clocks; callers without a clock call it once a frame.
	class ControllerPorts
	{
	public:
		static constexpr uint32_t MaxPlayers = 4;
		// About 1.5 ms of NTSC master clocks.
		static constexpr uint32_t SixButtonTimeout = 80000;

		ControllerPorts();

		void Reset();

		// Region bits of the version register.
		void SetRegion(bool overseas, bool pal);

		void SetDevice(uint32_t port, PortDevice device);
		PortDevice GetDevice(uint32_t port) const;

		// Pad state of player 0-3. Without a 4 Way Play, players 0 and 1 are ports 1 and 2.
		void SetButtons(uint32_t player, uint16_t buttons);
		uint16_t GetButtons(uint32_t player) const;

		// Byte access to $A10000-$A1001F (only the low 5 address bits are used; odd addresses
		// carry the registers, even addresses read the same value).
		uint8_t Read(uint32_t address);
		void Write(uint32_t address, uint8_t value);

		void AdvanceTime(uint32_t masterClocks);
		// Ends a frame for callers without a clock: equivalent to a long pause on TH.
		void OnFrame();

		// Snapshot of all state for save states.
		std::vector<uint8_t> Serialize() const;
		[[nodiscard]] bool Deserialize(std::span<const uint8_t> data);
	private:
		struct Port
		{
			PortDevice Device = PortDevice::None;
			uint8_t Data = 0;
			uint8_t Control = 0;
			uint8_t SerialControl = 0;
			uint8_t SixButtonPhase = 0;
			uint32_t SixButtonIdle = 0;
		};

		uint8_t ReadData(uint32_t port) const;
		void WriteData(uint32_t port, uint8_t value);
		// Lines driven by the pad (bits 0-5 active low, bit 6 TH as seen by the pad).
		uint8_t ReadPad(uint16_t buttons, bool th, bool sixButton, uint8_t phase) const;
		uint32_t GetPlayerForPort(uint32_t port) const;
		bool IsFourWayActive() const;
	private:
		Port m_Ports[3];
		uint16_t m_Buttons[MaxPlayers] = {};
		bool m_Overseas = true;
		bool m_PAL = false;
	};

}
