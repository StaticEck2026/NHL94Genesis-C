#include "Slapshot/MegaDrive/Vdp.h"

#include <algorithm>

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint32_t c_LinesNTSC = 262;
		constexpr uint32_t c_LinesPAL = 313;

		constexpr uint16_t c_CRAMMask = 0x0EEE;
		constexpr uint16_t c_VSRAMMask = 0x07FF;

		// Code register values (CD3-CD0) that select a target.
		constexpr uint8_t c_CodeVRAMRead = 0x0;
		constexpr uint8_t c_CodeVRAMWrite = 0x1;
		constexpr uint8_t c_CodeCRAMWrite = 0x3;
		constexpr uint8_t c_CodeVSRAMRead = 0x4;
		constexpr uint8_t c_CodeVSRAMWrite = 0x5;
		constexpr uint8_t c_CodeCRAMRead = 0x8;
		constexpr uint8_t c_CodeVRAMRead8 = 0xC;
		constexpr uint8_t c_CodeDma = 0x20;

		// Upper status bits are not driven by the chip and read back the 68000's prefetch; this is the
		// pattern most software sees. Bit 9 is "FIFO empty", always set because writes complete at once.
		constexpr uint16_t c_StatusFixedBits = 0x3600;

		// 15-step output ladder shared by the three intensities, see Vdp::ColorToRGBA.
		constexpr std::array<uint8_t, 15> c_Ladder = { 0, 18, 36, 55, 73, 91, 109, 128, 146, 164, 182, 200, 219, 237, 255 };
	}

	Vdp::Vdp()
		: m_VRAM(VRAMSize, 0), m_Framebuffer(MaxWidth * MaxHeight, 0xFF000000u)
	{
		Reset();
	}

	void Vdp::SetBus(VdpBus* bus)
	{
		m_Bus = bus;
	}

	void Vdp::SetVideoStandard(VideoStandard standard)
	{
		m_Standard = standard;
		m_Line %= GetLinesPerFrame();
	}

	void Vdp::Reset()
	{
		std::fill(m_VRAM.begin(), m_VRAM.end(), uint8_t{ 0 });
		m_CRAM.fill(0);
		m_VSRAM.fill(0);
		m_Registers.fill(0);

		m_Code = 0;
		m_Address = 0;
		m_WritePending = false;
		m_DmaFillPending = false;
		m_ReadBuffer = 0;
		m_HVLatched = false;
		m_HVLatch = 0;

		m_VIntPending = false;
		m_HIntPending = false;
		m_SpriteOverflow = false;
		m_SpriteCollision = false;
		m_OddFrame = false;
		m_VBlank = false;
		m_Z80Interrupt = false;
		m_PreviousLineDotOverflow = false;

		m_Line = 0;
		m_LineClocks = 0;
		m_HIntCounter = 0;

		UpdateAllColors();
		std::fill(m_Framebuffer.begin(), m_Framebuffer.end(), 0xFF000000u);
	}

	// ---------------------------------------------------------------------------------------------
	// Ports
	// ---------------------------------------------------------------------------------------------

	void Vdp::WriteControl(uint16_t value)
	{
		if (m_WritePending)
		{
			// Second command word: A15-A14 and CD5-CD2.
			m_WritePending = false;
			m_DmaFillPending = false;
			m_Address = static_cast<uint16_t>((m_Address & 0x3FFF) | ((value & 0x0003) << 14));
			uint8_t code = static_cast<uint8_t>((m_Code & 0x03) | ((value >> 2) & 0x3C));
			// CD5 (DMA request) can only be set while DMA is enabled in register 1.
			if ((m_Registers[1] & 0x10) == 0)
				code &= 0x1F;
			m_Code = code;

			if (m_Code & c_CodeDma)
			{
				switch (m_Registers[23] >> 6)
				{
					case 0:
					case 1:
						RunDmaTransfer();
						break;
					case 2:
						// The fill starts with the next data port write, which supplies the fill byte.
						m_DmaFillPending = true;
						break;
					default:
						RunDmaCopy();
						break;
				}
			}
			else if ((m_Code & 0x01) == 0)
			{
				// Setting up a read makes the chip fetch the first value straight away.
				FillReadBuffer();
			}
			return;
		}

		// Every first word updates A13-A0 and CD1-CD0, even when it turns out to be a register write.
		m_Address = static_cast<uint16_t>((m_Address & 0xC000) | (value & 0x3FFF));
		m_Code = static_cast<uint8_t>((m_Code & 0x3C) | (value >> 14));

		if ((value & 0xC000) == 0x8000)
			WriteRegister((value >> 8) & 0x1F, static_cast<uint8_t>(value & 0xFF));
		else
			m_WritePending = true;
	}

	void Vdp::WriteRegister(uint32_t index, uint8_t value)
	{
		if (index >= RegisterCount)
			return;
		// In mode 4 the chip only decodes registers 0-10.
		if (!IsMode5() && index > 10)
			return;

		if (index == 0)
		{
			// HV counter latch (register 0 bit 1). The real chip latches on the HL input (light gun); with
			// nothing connected the visible effect is that the counter freezes at the value it had when
			// the bit was set.
			const bool latch = (value & 0x02) != 0;
			if (latch && !m_HVLatched)
				m_HVLatch = ComputeHVCounter();
			m_HVLatched = latch;
		}
		m_Registers[index] = value;
	}

	void Vdp::AdvanceAddress()
	{
		m_Address = static_cast<uint16_t>(m_Address + GetAutoIncrement());
	}

	void Vdp::WriteTarget(uint16_t value)
	{
		switch (m_Code & 0x0F)
		{
			case c_CodeVRAMWrite:
				// The chip writes the two bytes separately: the high byte lands on the addressed byte and
				// the low byte on its neighbour in the same word, so a write to an odd address stores
				// the word byte-swapped.
				m_VRAM[m_Address] = static_cast<uint8_t>(value >> 8);
				m_VRAM[m_Address ^ 1] = static_cast<uint8_t>(value);
				break;
			case c_CodeCRAMWrite:
			{
				const uint32_t index = (m_Address >> 1) & 0x3F;
				m_CRAM[index] = value & c_CRAMMask;
				UpdateColor(index);
				break;
			}
			case c_CodeVSRAMWrite:
			{
				const uint32_t index = (m_Address >> 1) & 0x3F;
				if (index < VSRAMSize)
					m_VSRAM[index] = value & c_VSRAMMask;
				break;
			}
			default:
				// Invalid target: the write is lost but the address still advances.
				break;
		}
		AdvanceAddress();
	}

	void Vdp::WriteData(uint16_t value)
	{
		m_WritePending = false;
		WriteTarget(value);

		if (m_DmaFillPending)
		{
			m_DmaFillPending = false;
			RunDmaFill(value);
		}
	}

	void Vdp::FillReadBuffer()
	{
		switch (m_Code & 0x0F)
		{
			case c_CodeVRAMRead:
				m_ReadBuffer = ReadVRAM16(m_Address & 0xFFFE);
				break;
			case c_CodeVSRAMRead:
			{
				// Only 11 bits are stored; the others keep what the buffer held. Slots 40-63 do not
				// exist; the real chip returns a slot-dependent stale value there, here the buffer is
				// simply left unchanged.
				const uint32_t index = (m_Address >> 1) & 0x3F;
				if (index < VSRAMSize)
					m_ReadBuffer = static_cast<uint16_t>((m_ReadBuffer & ~c_VSRAMMask) | m_VSRAM[index]);
				break;
			}
			case c_CodeCRAMRead:
				// Only the 9 colour bits are stored; the others keep what the buffer held.
				m_ReadBuffer = static_cast<uint16_t>((m_ReadBuffer & ~c_CRAMMask) | m_CRAM[(m_Address >> 1) & 0x3F]);
				break;
			case c_CodeVRAMRead8:
				// Undocumented 8-bit VRAM read: one byte in the low half, the high half is stale.
				m_ReadBuffer = static_cast<uint16_t>((m_ReadBuffer & 0xFF00) | m_VRAM[m_Address ^ 1]);
				break;
			default:
				break;
		}
		AdvanceAddress();
	}

	uint16_t Vdp::ReadData()
	{
		m_WritePending = false;
		// The value returned is the one fetched earlier; the read then fetches the next one. (Reading
		// with a write target selected locks up a real console; here it returns the stale buffer.)
		const uint16_t value = m_ReadBuffer;
		FillReadBuffer();
		return value;
	}

	uint16_t Vdp::ReadStatus()
	{
		uint16_t value = c_StatusFixedBits;
		if (m_VIntPending)
			value |= 0x0080;
		if (m_SpriteOverflow)
			value |= 0x0040;
		if (m_SpriteCollision)
			value |= 0x0020;
		if (m_OddFrame)
			value |= 0x0010;
		if (m_VBlank || !IsDisplayEnabled())
			value |= 0x0008;

		uint32_t linearPixel = 0;
		const uint32_t hCounter = GetHCounterInternal(linearPixel) >> 1;
		const bool hBlank = IsH40() ? (hCounter >= 0xB3 || hCounter < 0x06) : (hCounter >= 0x93 || hCounter < 0x05);
		if (hBlank)
			value |= 0x0004;
		// DMA is instantaneous, so the only time the busy bit can be seen set is while a fill is armed.
		if (m_DmaFillPending)
			value |= 0x0002;
		if (m_Standard == VideoStandard::PAL)
			value |= 0x0001;

		m_WritePending = false;
		m_SpriteOverflow = false;
		m_SpriteCollision = false;
		return value;
	}

	// ---------------------------------------------------------------------------------------------
	// DMA. All three kinds run to completion inside the port write that starts them: there is no bus
	// timing model, the 68000 is not held and VRAM is updated at once.
	// ---------------------------------------------------------------------------------------------

	void Vdp::RunDmaTransfer()
	{
		uint32_t length = m_Registers[19] | (m_Registers[20] << 8);
		if (length == 0)
			length = 0x10000;

		// The source is a word address. Only its low 16 bits count up, so a transfer wraps inside the
		// 128 KB window it started in.
		const uint32_t sourceHigh = (m_Registers[23] & 0x7Fu) << 16;
		uint32_t sourceLow = m_Registers[21] | (m_Registers[22] << 8);

		for (uint32_t i = 0; i < length; i++)
		{
			const uint32_t address = ((sourceHigh | sourceLow) << 1) & 0x00FFFFFE;
			const uint16_t value = m_Bus ? m_Bus->ReadDmaWord(address) : uint16_t{ 0xFFFF };
			WriteTarget(value);
			sourceLow = (sourceLow + 1) & 0xFFFF;
		}

		m_Registers[19] = 0;
		m_Registers[20] = 0;
		m_Registers[21] = static_cast<uint8_t>(sourceLow);
		m_Registers[22] = static_cast<uint8_t>(sourceLow >> 8);
		m_Code &= 0x1F;
	}

	void Vdp::RunDmaFill(uint16_t value)
	{
		uint32_t length = m_Registers[19] | (m_Registers[20] << 8);
		if (length == 0)
			length = 0x10000;

		// The triggering data write has already been performed as a normal write and has advanced the
		// address. The fill then stores the high byte of that word once per length count.
		const uint8_t target = m_Code & 0x0F;
		if (target == c_CodeVRAMWrite)
		{
			const uint8_t fillByte = static_cast<uint8_t>(value >> 8);
			for (uint32_t i = 0; i < length; i++)
			{
				m_VRAM[m_Address] = fillByte;
				AdvanceAddress();
			}
		}
		else
		{
			// Fills aimed at CRAM or VSRAM store stale FIFO contents on the real chip. Here they store
			// the written word itself, which is what the few programs that do this expect to see.
			for (uint32_t i = 0; i < length; i++)
				WriteTarget(value);
		}

		// The source registers are left alone (the real chip also counts them up during a fill).
		m_Registers[19] = 0;
		m_Registers[20] = 0;
		m_Code &= 0x1F;
	}

	void Vdp::RunDmaCopy()
	{
		uint32_t length = m_Registers[19] | (m_Registers[20] << 8);
		if (length == 0)
			length = 0x10000;

		// Byte-by-byte copy inside VRAM, in ascending order, so an overlapping copy repeats the source.
		// Both addresses are in the chip's byte order, which is the 68000's with bit 0 inverted.
		uint32_t source = m_Registers[21] | (m_Registers[22] << 8);
		for (uint32_t i = 0; i < length; i++)
		{
			m_VRAM[m_Address ^ 1] = m_VRAM[source ^ 1];
			source = (source + 1) & 0xFFFF;
			AdvanceAddress();
		}

		m_Registers[19] = 0;
		m_Registers[20] = 0;
		m_Registers[21] = static_cast<uint8_t>(source);
		m_Registers[22] = static_cast<uint8_t>(source >> 8);
		m_Code &= 0x1F;
	}

	// ---------------------------------------------------------------------------------------------
	// HV counter
	// ---------------------------------------------------------------------------------------------

	// Returns the 9-bit internal H counter and the pixel position counted linearly from the start of
	// the line. BeginLine() is H counter 0.
	uint32_t Vdp::GetHCounterInternal(uint32_t& linearPixel) const
	{
		const uint32_t clocks = std::min(m_LineClocks, MasterClocksPerLine - 1);
		if (IsH40())
		{
			// 420 pixels per line. The real pixel clock slows down during horizontal sync; the position
			// is spread evenly over the line here.
			linearPixel = clocks * 420 / MasterClocksPerLine;
			// 0x000-0x16C, then 0x1C9-0x1FF.
			return linearPixel <= 0x16C ? linearPixel : linearPixel - 0x16D + 0x1C9;
		}

		// 342 pixels per line, 10 master clocks each: 0x000-0x127, then 0x1D2-0x1FF.
		linearPixel = clocks / 10;
		return linearPixel <= 0x127 ? linearPixel : linearPixel - 0x128 + 0x1D2;
	}

	uint16_t Vdp::ComputeHVCounter() const
	{
		uint32_t linearPixel = 0;
		const uint32_t hCounter = GetHCounterInternal(linearPixel);

		// The V counter steps a little after the end of active display (H counter 0x10A in H32, 0x14A in
		// H40), not when the H counter wraps.
		const uint32_t linesPerFrame = GetLinesPerFrame();
		uint32_t line = m_Line;
		if (linearPixel >= (IsH40() ? 0x14Au : 0x10Au))
			line = (line + 1) % linesPerFrame;

		// The 9-bit V counter jumps back near the end of the frame so that it ends on 0x1FF.
		// NTSC with V30 selected is not a stable picture on real hardware (the counter never reaches the
		// jump); it is treated here as counting straight through.
		uint32_t lastBeforeJump;
		if (m_Standard == VideoStandard::PAL)
			lastBeforeJump = IsV30() ? 0x10A : 0x102;
		else
			lastBeforeJump = IsV30() ? linesPerFrame - 1 : 0xEA;
		uint32_t vCounter = line <= lastBeforeJump ? line : line + 0x200 - linesPerFrame;

		// Interlaced modes replace bit 0 with the counter's top bit (mode 2 counts in half lines).
		if (IsInterlaceDouble())
			vCounter = ((vCounter << 1) & 0xFE) | ((vCounter >> 7) & 0x01);
		else if (IsInterlaced())
			vCounter = (vCounter & 0xFE) | ((vCounter >> 8) & 0x01);

		return static_cast<uint16_t>(((vCounter & 0xFF) << 8) | (hCounter >> 1));
	}

	uint16_t Vdp::ReadHVCounter() const
	{
		return m_HVLatched ? m_HVLatch : ComputeHVCounter();
	}

	// ---------------------------------------------------------------------------------------------
	// Timing and interrupts
	// ---------------------------------------------------------------------------------------------

	uint32_t Vdp::GetLinesPerFrame() const
	{
		return m_Standard == VideoStandard::PAL ? c_LinesPAL : c_LinesNTSC;
	}

	uint32_t Vdp::GetDisplayWidth() const
	{
		return IsH40() ? 320 : 256;
	}

	uint32_t Vdp::GetDisplayHeight() const
	{
		// V30 is only a valid picture on PAL machines. On NTSC it is still honoured here (240 active
		// lines out of 262) instead of reproducing the rolling picture real hardware gives.
		return IsV30() ? 240 : 224;
	}

	void Vdp::BeginLine()
	{
		m_LineClocks = 0;
		const uint32_t height = GetDisplayHeight();

		if (m_Line == 0)
			m_HIntCounter = m_Registers[10];

		if (m_Line < height)
		{
			RenderLine(m_Line);
		}
		else if (m_Line == height)
		{
			m_VBlank = true;
			m_VIntPending = true;
			m_Z80Interrupt = true;
		}
	}

	void Vdp::SetLineProgress(uint32_t masterClocks)
	{
		m_LineClocks = std::min(masterClocks, MasterClocksPerLine - 1);
	}

	void Vdp::EnterHBlank()
	{
		if (m_Line < GetDisplayHeight())
		{
			// The counter runs on every active line; when it is found at zero the interrupt is raised
			// and the counter starts again from register 10.
			if (m_HIntCounter == 0)
			{
				m_HIntPending = true;
				m_HIntCounter = m_Registers[10];
			}
			else
			{
				m_HIntCounter--;
			}
		}
		else
		{
			// Outside the active display the counter is held at the reload value.
			m_HIntCounter = m_Registers[10];
		}
	}

	void Vdp::EndLine()
	{
		m_Z80Interrupt = false;
		m_LineClocks = 0;

		m_Line++;
		if (m_Line >= GetLinesPerFrame())
		{
			m_Line = 0;
			m_VBlank = false;
			m_OddFrame = IsInterlaced() ? !m_OddFrame : false;
		}
	}

	uint8_t Vdp::GetInterruptLevel() const
	{
		if (m_VIntPending && (m_Registers[1] & 0x20))
			return 6;
		if (m_HIntPending && (m_Registers[0] & 0x10))
			return 4;
		return 0;
	}

	void Vdp::AcknowledgeInterrupt(uint8_t level)
	{
		if (level == 6)
			m_VIntPending = false;
		else if (level == 4)
			m_HIntPending = false;
	}

	// ---------------------------------------------------------------------------------------------
	// Colours
	// ---------------------------------------------------------------------------------------------

	uint32_t Vdp::ColorToRGBA(uint16_t cramValue, ColorIntensity intensity)
	{
		const uint32_t red = (cramValue >> 1) & 7;
		const uint32_t green = (cramValue >> 5) & 7;
		const uint32_t blue = (cramValue >> 9) & 7;

		const auto level = [intensity](uint32_t channel) -> uint32_t
		{
			switch (intensity)
			{
				case ColorIntensity::Shadow:    return c_Ladder[channel];
				case ColorIntensity::Highlight: return c_Ladder[channel + 7];
				default:                        return c_Ladder[channel * 2];
			}
		};

		return level(red) | (level(green) << 8) | (level(blue) << 16) | 0xFF000000u;
	}

	void Vdp::UpdateColor(uint32_t index)
	{
		const uint16_t value = m_CRAM[index];
		m_ColorLut[index] = ColorToRGBA(value, ColorIntensity::Normal);
		m_ColorLut[CRAMSize + index] = ColorToRGBA(value, ColorIntensity::Shadow);
		m_ColorLut[CRAMSize * 2 + index] = ColorToRGBA(value, ColorIntensity::Highlight);
	}

	void Vdp::UpdateAllColors()
	{
		for (uint32_t i = 0; i < CRAMSize; i++)
			UpdateColor(i);
	}

	// ---------------------------------------------------------------------------------------------
	// Direct access for tools and tests
	// ---------------------------------------------------------------------------------------------

	uint8_t Vdp::GetRegister(uint32_t index) const
	{
		return index < RegisterCount ? m_Registers[index] : uint8_t{ 0 };
	}

	void Vdp::SetRegister(uint32_t index, uint8_t value)
	{
		if (index < RegisterCount)
			m_Registers[index] = value;
	}

	void Vdp::WriteVRAM8(uint32_t address, uint8_t value)
	{
		m_VRAM[address & 0xFFFF] = value;
	}

	void Vdp::WriteVRAM16(uint32_t address, uint16_t value)
	{
		m_VRAM[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
		m_VRAM[(address + 1) & 0xFFFF] = static_cast<uint8_t>(value);
	}

	void Vdp::WriteCRAM(uint32_t index, uint16_t value)
	{
		if (index >= CRAMSize)
			return;
		m_CRAM[index] = value & c_CRAMMask;
		UpdateColor(index);
	}

	void Vdp::WriteVSRAM(uint32_t index, uint16_t value)
	{
		if (index < VSRAMSize)
			m_VSRAM[index] = value & c_VSRAMMask;
	}

	void Vdp::SetLayerEnabled(Layer layer, bool enabled)
	{
		const size_t index = static_cast<size_t>(layer);
		if (index < m_LayerEnabled.size())
			m_LayerEnabled[index] = enabled;
	}

	bool Vdp::IsLayerEnabled(Layer layer) const
	{
		const size_t index = static_cast<size_t>(layer);
		return index < m_LayerEnabled.size() && m_LayerEnabled[index];
	}

}
