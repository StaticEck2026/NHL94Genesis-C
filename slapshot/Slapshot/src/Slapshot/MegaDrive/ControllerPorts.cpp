#include "Slapshot/MegaDrive/ControllerPorts.h"

#include <algorithm>
#include <cstring>

namespace Slapshot::MegaDrive {

	namespace {

		constexpr uint8_t c_TH = 0x40;

	}

	ControllerPorts::ControllerPorts()
	{
		m_Ports[0].Device = PortDevice::ThreeButton;
		m_Ports[1].Device = PortDevice::ThreeButton;
		Reset();
	}

	void ControllerPorts::Reset()
	{
		for (Port& port : m_Ports)
		{
			// Power-on: every line an input, data latches clear.
			port.Data = 0;
			port.Control = 0;
			port.SerialControl = 0;
			port.SixButtonPhase = 0;
			port.SixButtonIdle = 0;
		}
	}

	void ControllerPorts::SetRegion(bool overseas, bool pal)
	{
		m_Overseas = overseas;
		m_PAL = pal;
	}

	void ControllerPorts::SetDevice(uint32_t port, PortDevice device)
	{
		if (port >= 3)
			return;
		// The adaptor is only meaningful on port 1; it takes port 2 with it.
		if (device == PortDevice::EA4WayPlay && port != 0)
			return;
		if (m_Ports[port].Device == PortDevice::EA4WayPlay && device != PortDevice::EA4WayPlay)
			m_Ports[1].Device = PortDevice::ThreeButton;
		m_Ports[port].Device = device;
		m_Ports[port].SixButtonPhase = 0;
		if (device == PortDevice::EA4WayPlay)
			m_Ports[1].Device = PortDevice::None;
	}

	PortDevice ControllerPorts::GetDevice(uint32_t port) const
	{
		return port < 3 ? m_Ports[port].Device : PortDevice::None;
	}

	void ControllerPorts::SetButtons(uint32_t player, uint16_t buttons)
	{
		if (player < MaxPlayers)
			m_Buttons[player] = buttons;
	}

	uint16_t ControllerPorts::GetButtons(uint32_t player) const
	{
		return player < MaxPlayers ? m_Buttons[player] : 0;
	}

	bool ControllerPorts::IsFourWayActive() const
	{
		return m_Ports[0].Device == PortDevice::EA4WayPlay;
	}

	uint32_t ControllerPorts::GetPlayerForPort(uint32_t port) const
	{
		return port;
	}

	uint8_t ControllerPorts::ReadPad(uint16_t buttons, bool th, bool sixButton, uint8_t phase) const
	{
		auto line = [buttons](uint16_t button) -> uint8_t { return (buttons & button) ? 0 : 1; };

		uint8_t value;
		if (th)
		{
			if (sixButton && phase == 6)
				value = static_cast<uint8_t>(line(PadButton::Z) | line(PadButton::Y) << 1 | line(PadButton::X) << 2 | line(PadButton::Mode) << 3);
			else
				value = static_cast<uint8_t>(line(PadButton::Up) | line(PadButton::Down) << 1 | line(PadButton::Left) << 2 | line(PadButton::Right) << 3);
			value |= static_cast<uint8_t>(line(PadButton::B) << 4 | line(PadButton::C) << 5);
		}
		else
		{
			if (sixButton && phase == 5)
				value = 0x00; // identifies a 6-button pad
			else if (sixButton && phase == 7)
				value = 0x0F;
			else
				value = static_cast<uint8_t>(line(PadButton::Up) | line(PadButton::Down) << 1);
			value |= static_cast<uint8_t>(line(PadButton::A) << 4 | line(PadButton::Start) << 5);
		}
		return static_cast<uint8_t>(value | (th ? c_TH : 0));
	}

	uint8_t ControllerPorts::ReadData(uint32_t index) const
	{
		const Port& port = m_Ports[index];

		// Lines with no device float high.
		uint8_t input = 0x7F;
		// TH as the pad sees it: driven by the console when it is an output, pulled up otherwise.
		bool th = (port.Control & c_TH) ? (port.Data & c_TH) != 0 : true;

		switch (port.Device)
		{
			case PortDevice::None:
				break;
			case PortDevice::ThreeButton:
				input = ReadPad(m_Buttons[GetPlayerForPort(index)], th, false, 0);
				break;
			case PortDevice::SixButton:
				input = ReadPad(m_Buttons[GetPlayerForPort(index)], th, true, port.SixButtonPhase);
				break;
			case PortDevice::EA4WayPlay:
			{
				// Port 2's data latch bits 4-6 select a pad; 7 (or anything above 3) is the
				// adaptor's identification state, in which the data lines read low.
				uint8_t select = (m_Ports[1].Data >> 4) & 7;
				if (select < MaxPlayers)
					input = ReadPad(m_Buttons[select], th, false, 0);
				else
					input = static_cast<uint8_t>(0x70 & (th ? 0x7F : 0x3F));
				break;
			}
		}

		// Output bits read back the latch; bit 7 always reads the latch.
		uint8_t outputs = static_cast<uint8_t>(port.Control | 0x80);
		return static_cast<uint8_t>((port.Data & outputs) | (input & ~outputs & 0x7F));
	}

	void ControllerPorts::WriteData(uint32_t index, uint8_t value)
	{
		Port& port = m_Ports[index];
		bool oldTH = (port.Control & c_TH) ? (port.Data & c_TH) != 0 : true;
		port.Data = value;
		bool newTH = (port.Control & c_TH) ? (port.Data & c_TH) != 0 : true;

		if (port.Device == PortDevice::SixButton && oldTH != newTH)
		{
			port.SixButtonPhase = static_cast<uint8_t>((port.SixButtonPhase + 1) & 7);
			port.SixButtonIdle = 0;
		}
	}

	uint8_t ControllerPorts::Read(uint32_t address)
	{
		switch ((address & 0x1F) >> 1)
		{
			case 0x0:
				// Version: bit 7 overseas, bit 6 PAL, bit 5 no expansion unit, bits 0-3 hardware
				// version (1 = with TMSS).
				return static_cast<uint8_t>((m_Overseas ? 0x80 : 0) | (m_PAL ? 0x40 : 0) | 0x20 | 0x01);
			case 0x1: return ReadData(0);
			case 0x2: return ReadData(1);
			case 0x3: return ReadData(2);
			case 0x4: return m_Ports[0].Control;
			case 0x5: return m_Ports[1].Control;
			case 0x6: return m_Ports[2].Control;
			// Serial transmit/receive registers: no serial devices are emulated.
			case 0x7: case 0xA: case 0xD: return 0xFF;
			case 0x8: case 0xB: case 0xE: return 0x00;
			case 0x9: return m_Ports[0].SerialControl;
			case 0xC: return m_Ports[1].SerialControl;
			case 0xF: return m_Ports[2].SerialControl;
		}
		return 0xFF;
	}

	void ControllerPorts::Write(uint32_t address, uint8_t value)
	{
		switch ((address & 0x1F) >> 1)
		{
			case 0x1: WriteData(0, value); break;
			case 0x2: WriteData(1, value); break;
			case 0x3: WriteData(2, value); break;
			case 0x4: case 0x5: case 0x6:
			{
				uint32_t index = ((address & 0x1F) >> 1) - 4;
				Port& port = m_Ports[index];
				bool oldTH = (port.Control & c_TH) ? (port.Data & c_TH) != 0 : true;
				port.Control = value;
				bool newTH = (port.Control & c_TH) ? (port.Data & c_TH) != 0 : true;
				if (port.Device == PortDevice::SixButton && oldTH != newTH)
				{
					port.SixButtonPhase = static_cast<uint8_t>((port.SixButtonPhase + 1) & 7);
					port.SixButtonIdle = 0;
				}
				break;
			}
			case 0x9: m_Ports[0].SerialControl = value & 0xF8; break;
			case 0xC: m_Ports[1].SerialControl = value & 0xF8; break;
			case 0xF: m_Ports[2].SerialControl = value & 0xF8; break;
			default: break; // version and serial data registers ignore writes
		}
	}

	void ControllerPorts::AdvanceTime(uint32_t masterClocks)
	{
		for (Port& port : m_Ports)
		{
			if (port.SixButtonPhase == 0)
				continue;
			port.SixButtonIdle = static_cast<uint32_t>(std::min<uint64_t>(static_cast<uint64_t>(port.SixButtonIdle) + masterClocks, SixButtonTimeout));
			if (port.SixButtonIdle >= SixButtonTimeout)
			{
				// The pad's counter starts again from the phase matching the current TH level.
				bool th = (port.Control & c_TH) ? (port.Data & c_TH) != 0 : true;
				port.SixButtonPhase = th ? 0 : 1;
				port.SixButtonIdle = 0;
			}
		}
	}

	void ControllerPorts::OnFrame()
	{
		AdvanceTime(SixButtonTimeout);
	}

	std::vector<uint8_t> ControllerPorts::Serialize() const
	{
		std::vector<uint8_t> out;
		for (const Port& port : m_Ports)
		{
			out.push_back(static_cast<uint8_t>(port.Device));
			out.push_back(port.Data);
			out.push_back(port.Control);
			out.push_back(port.SerialControl);
			out.push_back(port.SixButtonPhase);
			for (int shift = 0; shift < 32; shift += 8)
				out.push_back(static_cast<uint8_t>(port.SixButtonIdle >> shift));
		}
		return out;
	}

	bool ControllerPorts::Deserialize(std::span<const uint8_t> data)
	{
		constexpr size_t portSize = 9;
		if (data.size() != portSize * 3)
			return false;
		for (size_t i = 0; i < 3; i++)
		{
			if (data[i * portSize] > static_cast<uint8_t>(PortDevice::EA4WayPlay) || data[i * portSize + 4] > 7)
				return false;
		}
		for (size_t i = 0; i < 3; i++)
		{
			const uint8_t* bytes = &data[i * portSize];
			Port& port = m_Ports[i];
			port.Device = static_cast<PortDevice>(bytes[0]);
			port.Data = bytes[1];
			port.Control = bytes[2];
			port.SerialControl = bytes[3];
			port.SixButtonPhase = bytes[4];
			port.SixButtonIdle = static_cast<uint32_t>(bytes[5]) | static_cast<uint32_t>(bytes[6]) << 8 | static_cast<uint32_t>(bytes[7]) << 16 | static_cast<uint32_t>(bytes[8]) << 24;
		}
		return true;
	}

}
