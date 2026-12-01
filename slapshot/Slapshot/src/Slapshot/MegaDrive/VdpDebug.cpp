#include "Slapshot/MegaDrive/Vdp.h"

#include <algorithm>

// Inspection helpers for the editor and for agent tools, and state save / restore. None of this is on
// the emulation path.

namespace Slapshot::MegaDrive {

	namespace {
		constexpr uint32_t c_StateMagic = 0x50445653;   // "SVDP" in file order
		constexpr uint32_t c_StateVersion = 1;
		// Everything in front of the VRAM image, see Vdp::Serialize.
		constexpr size_t c_StateHeaderSize = 264;
		constexpr size_t c_StateSize = c_StateHeaderSize + Vdp::VRAMSize;

		constexpr uint16_t c_CRAMMask = 0x0EEE;
		constexpr uint16_t c_VSRAMMask = 0x07FF;

		class StateWriter
		{
		public:
			explicit StateWriter(std::vector<uint8_t>& out)
				: m_Out(out)
			{
			}

			void U8(uint8_t value) { m_Out.push_back(value); }
			void Bool(bool value) { m_Out.push_back(value ? 1 : 0); }
			void U16(uint16_t value)
			{
				U8(static_cast<uint8_t>(value));
				U8(static_cast<uint8_t>(value >> 8));
			}
			void U32(uint32_t value)
			{
				U16(static_cast<uint16_t>(value));
				U16(static_cast<uint16_t>(value >> 16));
			}

		private:
			std::vector<uint8_t>& m_Out;
		};

		// Reads little-endian values; any read past the end, or a boolean that is not 0 or 1, marks the
		// reader as failed and yields zero.
		class StateReader
		{
		public:
			explicit StateReader(std::span<const uint8_t> data)
				: m_Data(data)
			{
			}

			uint8_t U8()
			{
				if (m_Position >= m_Data.size())
				{
					m_Failed = true;
					return 0;
				}
				return m_Data[m_Position++];
			}
			bool Bool()
			{
				const uint8_t value = U8();
				if (value > 1)
					m_Failed = true;
				return value == 1;
			}
			uint16_t U16()
			{
				const uint16_t low = U8();
				const uint16_t high = U8();
				return static_cast<uint16_t>(low | (high << 8));
			}
			uint32_t U32()
			{
				const uint32_t low = U16();
				const uint32_t high = U16();
				return low | (high << 16);
			}

			[[nodiscard]] bool Failed() const { return m_Failed; }
			[[nodiscard]] bool AtEnd() const { return m_Position == m_Data.size(); }

		private:
			std::span<const uint8_t> m_Data;
			size_t m_Position = 0;
			bool m_Failed = false;
		};
	}

	void Vdp::RenderPalettes(uint32_t* out) const
	{
		for (uint32_t i = 0; i < CRAMSize; i++)
			out[i] = m_ColorLut[i];
	}

	void Vdp::RenderTiles(uint32_t paletteLine, uint32_t firstTile, uint32_t tileCount, uint32_t tilesPerRow,
		std::vector<uint32_t>& out, uint32_t& width, uint32_t& height, bool transparentZero) const
	{
		// The viewer always shows 8x8 patterns, also in interlace mode 2 where the chip pairs them up.
		tilesPerRow = std::max(tilesPerRow, 1u);
		tileCount = std::min(tileCount, VRAMSize / 32);
		const uint32_t rows = (tileCount + tilesPerRow - 1) / tilesPerRow;
		width = tilesPerRow * 8;
		height = rows * 8;
		out.assign(static_cast<size_t>(width) * height, 0u);

		const uint8_t attributes = static_cast<uint8_t>((paletteLine & 3) << 4);
		for (uint32_t i = 0; i < tileCount; i++)
		{
			const uint32_t tile = (firstTile + i) & 0x7FF;
			const uint32_t originX = (i % tilesPerRow) * 8;
			const uint32_t originY = (i / tilesPerRow) * 8;
			for (uint32_t row = 0; row < 8; row++)
			{
				uint8_t pixels[8];
				DecodeTileRow(pixels, tile * 32 + row * 4, attributes, false);
				uint32_t* destination = &out[static_cast<size_t>(originY + row) * width + originX];
				for (uint32_t x = 0; x < 8; x++)
					destination[x] = (transparentZero && (pixels[x] & 0x0F) == 0) ? 0u : m_ColorLut[pixels[x] & 0x3F];
			}
		}
	}

	void Vdp::RenderPlane(Plane plane, std::vector<uint32_t>& out, uint32_t& width, uint32_t& height) const
	{
		uint32_t columns = 0;
		uint32_t rows = 0;
		uint32_t nameBase = 0;
		if (plane == Plane::Window)
		{
			columns = IsH40() ? 64 : 32;
			rows = 32;
			nameBase = GetWindowBase();
		}
		else
		{
			GetPlaneSize(columns, rows);
			nameBase = plane == Plane::A ? GetPlaneABase() : GetPlaneBBase();
		}

		const bool interlaceDouble = IsInterlaceDouble();
		const uint32_t cellHeight = interlaceDouble ? 16 : 8;
		const uint32_t tileMask = interlaceDouble ? 0x3FF : 0x7FF;
		const uint32_t tileShift = interlaceDouble ? 6 : 5;

		width = columns * 8;
		height = rows * cellHeight;
		out.assign(static_cast<size_t>(width) * height, 0u);

		for (uint32_t row = 0; row < rows; row++)
		{
			for (uint32_t column = 0; column < columns; column++)
			{
				const uint16_t entry = ReadVRAM16(nameBase + (row * columns + column) * 2);
				const uint8_t attributes = static_cast<uint8_t>((entry >> 9) & 0x30);
				const bool flipHorizontal = (entry & 0x0800) != 0;
				const bool flipVertical = (entry & 0x1000) != 0;
				for (uint32_t y = 0; y < cellHeight; y++)
				{
					const uint32_t patternRow = flipVertical ? cellHeight - 1 - y : y;
					uint8_t pixels[8];
					DecodeTileRow(pixels, ((entry & tileMask) << tileShift) + patternRow * 4, attributes, flipHorizontal);
					uint32_t* destination = &out[static_cast<size_t>(row * cellHeight + y) * width + column * 8];
					for (uint32_t x = 0; x < 8; x++)
						destination[x] = (pixels[x] & 0x0F) == 0 ? 0u : m_ColorLut[pixels[x] & 0x3F];
				}
			}
		}
	}

	std::vector<Vdp::SpriteInfo> Vdp::GetSprites() const
	{
		const uint32_t maxSprites = IsH40() ? 80 : 64;
		const uint32_t table = GetSpriteTableBase();
		const bool interlaceDouble = IsInterlaceDouble();

		std::vector<SpriteInfo> sprites;
		sprites.reserve(maxSprites);

		uint32_t index = 0;
		for (uint32_t visited = 0; visited < maxSprites; visited++)
		{
			const uint32_t address = table + index * 8;
			const uint16_t rawY = ReadVRAM16(address);
			const uint16_t sizeAndLink = ReadVRAM16(address + 2);
			const uint16_t name = ReadVRAM16(address + 4);
			const uint16_t rawX = ReadVRAM16(address + 6);

			SpriteInfo info;
			info.Index = index;
			info.X = static_cast<int32_t>(rawX & 0x1FF) - 128;
			info.Y = interlaceDouble ? static_cast<int32_t>(rawY & 0x3FF) - 256 : static_cast<int32_t>(rawY & 0x1FF) - 128;
			info.Width = (((sizeAndLink >> 10) & 3) + 1) * 8;
			info.Height = (((sizeAndLink >> 8) & 3) + 1) * (interlaceDouble ? 16 : 8);
			info.Tile = name & (interlaceDouble ? 0x3FFu : 0x7FFu);
			info.Palette = static_cast<uint8_t>((name >> 13) & 3);
			info.Priority = (name & 0x8000) != 0;
			info.VFlip = (name & 0x1000) != 0;
			info.HFlip = (name & 0x0800) != 0;
			info.Link = static_cast<uint8_t>(sizeAndLink & 0x7F);
			sprites.push_back(info);

			if (info.Link == 0 || info.Link >= maxSprites)
				break;
			index = info.Link;
		}
		return sprites;
	}

	// ---------------------------------------------------------------------------------------------
	// State. Little-endian, fixed size:
	//   magic, version, video standard, 24 registers, control latch, HV latch, flags, line position,
	//   HINT counter, CRAM (64 words), VSRAM (40 words), VRAM (65536 bytes).
	// ---------------------------------------------------------------------------------------------

	void Vdp::Serialize(std::vector<uint8_t>& out) const
	{
		out.clear();
		out.reserve(c_StateSize);
		StateWriter writer(out);

		writer.U32(c_StateMagic);
		writer.U32(c_StateVersion);
		writer.U8(static_cast<uint8_t>(m_Standard));
		for (const uint8_t value : m_Registers)
			writer.U8(value);

		writer.U8(m_Code);
		writer.U16(m_Address);
		writer.Bool(m_WritePending);
		writer.Bool(m_DmaFillPending);
		writer.U16(m_ReadBuffer);
		writer.Bool(m_HVLatched);
		writer.U16(m_HVLatch);

		writer.Bool(m_VIntPending);
		writer.Bool(m_HIntPending);
		writer.Bool(m_SpriteOverflow);
		writer.Bool(m_SpriteCollision);
		writer.Bool(m_OddFrame);
		writer.Bool(m_VBlank);
		writer.Bool(m_Z80Interrupt);
		writer.Bool(m_PreviousLineDotOverflow);

		writer.U16(static_cast<uint16_t>(m_Line));
		writer.U16(static_cast<uint16_t>(m_LineClocks));
		writer.U8(m_HIntCounter);

		for (const uint16_t value : m_CRAM)
			writer.U16(value);
		for (const uint16_t value : m_VSRAM)
			writer.U16(value);
		out.insert(out.end(), m_VRAM.begin(), m_VRAM.end());
	}

	bool Vdp::Deserialize(std::span<const uint8_t> data)
	{
		if (data.size() != c_StateSize)
			return false;

		StateReader reader(data.first(c_StateHeaderSize));
		if (reader.U32() != c_StateMagic || reader.U32() != c_StateVersion || reader.Failed())
			return false;

		// Everything is read and checked before any member changes, so a rejected state leaves the VDP
		// as it was.
		const uint8_t standard = reader.U8();
		std::array<uint8_t, RegisterCount> registers{};
		for (uint8_t& value : registers)
			value = reader.U8();

		const uint8_t code = reader.U8();
		const uint16_t address = reader.U16();
		const bool writePending = reader.Bool();
		const bool dmaFillPending = reader.Bool();
		const uint16_t readBuffer = reader.U16();
		const bool hvLatched = reader.Bool();
		const uint16_t hvLatch = reader.U16();

		const bool vIntPending = reader.Bool();
		const bool hIntPending = reader.Bool();
		const bool spriteOverflow = reader.Bool();
		const bool spriteCollision = reader.Bool();
		const bool oddFrame = reader.Bool();
		const bool vBlank = reader.Bool();
		const bool z80Interrupt = reader.Bool();
		const bool previousLineDotOverflow = reader.Bool();

		const uint32_t line = reader.U16();
		const uint32_t lineClocks = reader.U16();
		const uint8_t hIntCounter = reader.U8();

		std::array<uint16_t, CRAMSize> cram{};
		for (uint16_t& value : cram)
			value = reader.U16();
		std::array<uint16_t, VSRAMSize> vsram{};
		for (uint16_t& value : vsram)
			value = reader.U16();

		if (reader.Failed() || !reader.AtEnd())
			return false;

		if (standard > static_cast<uint8_t>(VideoStandard::PAL) || code > 0x3F)
			return false;
		const uint32_t linesPerFrame = standard == static_cast<uint8_t>(VideoStandard::PAL) ? 313u : 262u;
		if (line >= linesPerFrame || lineClocks >= MasterClocksPerLine)
			return false;
		for (const uint16_t value : cram)
		{
			if (value & ~c_CRAMMask)
				return false;
		}
		for (const uint16_t value : vsram)
		{
			if (value & ~c_VSRAMMask)
				return false;
		}

		m_Standard = static_cast<VideoStandard>(standard);
		m_Registers = registers;
		m_Code = code;
		m_Address = address;
		m_WritePending = writePending;
		m_DmaFillPending = dmaFillPending;
		m_ReadBuffer = readBuffer;
		m_HVLatched = hvLatched;
		m_HVLatch = hvLatch;
		m_VIntPending = vIntPending;
		m_HIntPending = hIntPending;
		m_SpriteOverflow = spriteOverflow;
		m_SpriteCollision = spriteCollision;
		m_OddFrame = oddFrame;
		m_VBlank = vBlank;
		m_Z80Interrupt = z80Interrupt;
		m_PreviousLineDotOverflow = previousLineDotOverflow;
		m_Line = line;
		m_LineClocks = lineClocks;
		m_HIntCounter = hIntCounter;
		m_CRAM = cram;
		m_VSRAM = vsram;
		std::copy(data.end() - VRAMSize, data.end(), m_VRAM.begin());

		UpdateAllColors();
		return true;
	}

}
