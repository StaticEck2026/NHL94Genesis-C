#pragma once

#include "Slapshot/Core/Base.h"

#include <array>
#include <span>
#include <vector>

namespace Slapshot::MegaDrive {

	enum class VideoStandard : uint8_t
	{
		NTSC,
		PAL
	};

	// The 68000-side bus as seen by the VDP. Only used by 68k->VDP DMA.
	class VdpBus
	{
	public:
		virtual ~VdpBus() = default;

		// Address is even and masked to 24 bits.
		virtual uint16_t ReadDmaWord(uint32_t address) = 0;
	};

	// Sega Mega Drive video display processor (Yamaha YM7101 / 315-5313), mode 5.
	//
	// The renderer is line accurate: BeginLine() draws one whole scanline from the state the chip has at
	// that moment, so anything a program changes between lines (scroll, palette, registers, from a
	// horizontal interrupt handler or otherwise) affects only the following lines. Changes made in the
	// middle of a line's active display do not split that line.
	//
	// Simplifications versus the real chip (each is repeated at the place it happens):
	//  * Mode 4 (register 1 bit 2 clear, the Master System compatibility mode) is not rendered: the
	//    display shows the backdrop colour. The mode 4 register write restriction (only registers 0-10
	//    are writable) is honoured.
	//  * DMA completes instantly inside the port write that starts it. There is no FIFO or bus-timing
	//    model, so the FIFO status bits are fixed (empty) and the DMA busy bit is only observed set
	//    between arming a VRAM fill and the data write that triggers it.
	//  * Sprites are read from VRAM when the line is drawn. The chip's internal sprite attribute cache
	//    (Y, size and link words latched on VRAM writes) and the one-line-early sprite evaluation are
	//    not modelled.
	//  * Interlace mode 2 is drawn as a normal progressive picture, one field per frame, with the
	//    doubled (8x16) tile addressing and the field selected by the odd-frame flag.
	//  * The window/plane A "left window with fine-scrolled plane A" column glitch is not reproduced.
	class Vdp
	{
	public:
		static constexpr uint32_t MaxWidth = 320;
		static constexpr uint32_t MaxHeight = 240;
		static constexpr uint32_t MasterClocksPerLine = 3420;
		static constexpr uint32_t VRAMSize = 0x10000;
		static constexpr uint32_t CRAMSize = 64;
		static constexpr uint32_t VSRAMSize = 40;
		static constexpr uint32_t RegisterCount = 24;

		enum class Plane : uint8_t
		{
			A,
			B,
			Window
		};

		enum class Layer : uint8_t
		{
			PlaneA,
			PlaneB,
			Window,
			Sprites
		};

		enum class ColorIntensity : uint8_t
		{
			Normal,
			Shadow,
			Highlight
		};

		// One entry of the sprite attribute table, decoded.
		struct SpriteInfo
		{
			uint32_t Index = 0;      // position in the sprite attribute table
			int32_t X = 0;           // screen position of the left edge (table value - 128)
			int32_t Y = 0;           // screen position of the top edge (table value - 128; - 256 in interlace mode 2)
			uint32_t Width = 0;      // pixels
			uint32_t Height = 0;     // pixels (cells are 16 lines tall in interlace mode 2)
			uint32_t Tile = 0;       // first pattern index
			uint8_t Palette = 0;     // 0..3
			bool Priority = false;
			bool HFlip = false;
			bool VFlip = false;
			uint8_t Link = 0;        // next sprite, 0 ends the list
		};

	public:
		Vdp();

		void SetBus(VdpBus* bus);
		void SetVideoStandard(VideoStandard standard);
		[[nodiscard]] VideoStandard GetVideoStandard() const { return m_Standard; }

		// Power-on state: all registers and memories zero, line 0. Keeps the bus, the video standard and
		// the debug layer toggles.
		void Reset();

		// 68000 port interface ($C00000 data, $C00004 control, $C00008 HV counter), 16-bit accesses.
		void WriteControl(uint16_t value);
		void WriteData(uint16_t value);
		uint16_t ReadData();
		uint16_t ReadStatus();
		[[nodiscard]] uint16_t ReadHVCounter() const;

		// Timing interface, driven by the console once per scanline in this order:
		//   BeginLine()       start of the line's active display. Draws the line if it is inside the active
		//                     area; on the first line after the active area sets VBlank, makes the vertical
		//                     interrupt pending and asserts the Z80 interrupt line.
		//   SetLineProgress() any number of times while the CPU runs, so the HV counter and the HBlank
		//                     status bit move.
		//   EnterHBlank()     end of the line's active display: runs the horizontal interrupt counter.
		//   EndLine()         advances to the next line.
		void BeginLine();
		void SetLineProgress(uint32_t masterClocks);
		void EnterHBlank();
		void EndLine();

		[[nodiscard]] uint32_t GetLine() const { return m_Line; }
		[[nodiscard]] uint32_t GetLinesPerFrame() const;

		// Highest pending and enabled interrupt level for the 68000: 6 = vertical, 4 = horizontal, 0 = none.
		[[nodiscard]] uint8_t GetInterruptLevel() const;
		// Level 6 clears the vertical interrupt pending flag, level 4 the horizontal one.
		void AcknowledgeInterrupt(uint8_t level);
		// The Z80 /INT line: asserted for the first scanline of VBlank.
		[[nodiscard]] bool IsZ80InterruptAsserted() const { return m_Z80Interrupt; }

		// Output picture: RGBA8 (bytes R,G,B,A in memory), MaxWidth x MaxHeight, row stride MaxWidth.
		// Only GetDisplayWidth() x GetDisplayHeight() pixels in the top left corner are meaningful.
		[[nodiscard]] const uint32_t* GetFramebuffer() const { return m_Framebuffer.data(); }
		[[nodiscard]] uint32_t GetDisplayWidth() const;    // 256 (H32) or 320 (H40)
		[[nodiscard]] uint32_t GetDisplayHeight() const;   // 224 (V28) or 240 (V30)

		// Inspection.
		[[nodiscard]] std::span<const uint8_t> GetVRAM() const { return m_VRAM; }
		[[nodiscard]] std::span<const uint16_t> GetCRAM() const { return m_CRAM; }
		[[nodiscard]] std::span<const uint16_t> GetVSRAM() const { return m_VSRAM; }
		// Returns 0 for an index outside 0..23.
		[[nodiscard]] uint8_t GetRegister(uint32_t index) const;
		[[nodiscard]] bool IsVBlank() const { return m_VBlank; }
		[[nodiscard]] bool IsOddFrame() const { return m_OddFrame; }
		[[nodiscard]] bool IsVerticalInterruptPending() const { return m_VIntPending; }
		[[nodiscard]] bool IsHorizontalInterruptPending() const { return m_HIntPending; }

		// Direct pokes for tools and tests. They bypass the port protocol (no latch, no auto-increment, no
		// mode 4 restriction); out-of-range indices are ignored and addresses wrap.
		void SetRegister(uint32_t index, uint8_t value);
		void WriteVRAM8(uint32_t address, uint8_t value);
		void WriteVRAM16(uint32_t address, uint16_t value);   // big-endian, as the 68000 sees it
		void WriteCRAM(uint32_t index, uint16_t value);       // masked to 9-bit colour
		void WriteVSRAM(uint32_t index, uint16_t value);      // masked to 11 bits

		// Converts a CRAM value (0000BBB0GGG0RRR0) to RGBA8. Each 3-bit channel c maps onto a 15-step
		// ladder L(n) = round(n * 255 / 14):
		//   normal    L(2c)   =   0  36  73 109 146 182 219 255
		//   shadow    L(c)    =   0  18  36  55  73  91 109 128
		//   highlight L(c+7)  = 128 146 164 182 200 219 237 255
		[[nodiscard]] static uint32_t ColorToRGBA(uint16_t cramValue, ColorIntensity intensity = ColorIntensity::Normal);

		// Writes the 64 CRAM colours as a 16 wide, 4 high RGBA picture.
		void RenderPalettes(uint32_t* out) const;

		// Tile viewer: draws tileCount 8x8 patterns starting at firstTile (indices wrap at 2048),
		// tilesPerRow to a row, with palette line 0..3. Colour 0 is drawn with alpha 0 when
		// transparentZero is set, otherwise as the palette line's colour 0.
		void RenderTiles(uint32_t paletteLine, uint32_t firstTile, uint32_t tileCount, uint32_t tilesPerRow,
			std::vector<uint32_t>& out, uint32_t& width, uint32_t& height, bool transparentZero = false) const;

		// Draws a whole name table, unscrolled, using the current registers. Colour 0 pixels have alpha 0.
		void RenderPlane(Plane plane, std::vector<uint32_t>& out, uint32_t& width, uint32_t& height) const;

		// The sprite attribute table in link order, starting at sprite 0.
		[[nodiscard]] std::vector<SpriteInfo> GetSprites() const;

		// Debug layer toggles. Not part of the saved state.
		void SetLayerEnabled(Layer layer, bool enabled);
		[[nodiscard]] bool IsLayerEnabled(Layer layer) const;

		// State save / restore. The picture of the frame in progress is not part of the state: after a
		// restore the framebuffer holds whatever it held before, and is complete again after one frame.
		// Deserialize returns false and leaves the VDP untouched if the data is malformed.
		void Serialize(std::vector<uint8_t>& out) const;
		[[nodiscard]] bool Deserialize(std::span<const uint8_t> data);

	private:
		// Line buffers hold one byte per pixel: bits 0-3 colour, bits 4-5 palette line, bit 6 priority.
		// 16 pixels of padding on both sides let partially visible tiles be written without clipping.
		static constexpr uint32_t c_LinePadding = 16;
		static constexpr uint32_t c_LineBufferSize = c_LinePadding + MaxWidth + c_LinePadding;

		[[nodiscard]] bool IsMode5() const { return (m_Registers[1] & 0x04) != 0; }
		[[nodiscard]] bool IsDisplayEnabled() const { return (m_Registers[1] & 0x40) != 0; }
		[[nodiscard]] bool IsH40() const { return (m_Registers[12] & 0x01) != 0; }
		[[nodiscard]] bool IsV30() const { return (m_Registers[1] & 0x08) != 0; }
		[[nodiscard]] bool IsInterlaced() const { return (m_Registers[12] & 0x02) != 0; }
		[[nodiscard]] bool IsInterlaceDouble() const { return (m_Registers[12] & 0x06) == 0x06; }
		[[nodiscard]] uint8_t GetAutoIncrement() const { return m_Registers[15]; }
		[[nodiscard]] uint16_t ReadVRAM16(uint32_t address) const
		{
			return static_cast<uint16_t>((m_VRAM[address & 0xFFFF] << 8) | m_VRAM[(address + 1) & 0xFFFF]);
		}
		[[nodiscard]] uint32_t GetPlaneABase() const { return (m_Registers[2] & 0x38u) << 10; }
		[[nodiscard]] uint32_t GetPlaneBBase() const { return (m_Registers[4] & 0x07u) << 13; }
		[[nodiscard]] uint32_t GetWindowBase() const;
		[[nodiscard]] uint32_t GetSpriteTableBase() const;
		void GetPlaneSize(uint32_t& columns, uint32_t& rows) const;

		void WriteRegister(uint32_t index, uint8_t value);
		void WriteTarget(uint16_t value);
		void FillReadBuffer();
		void AdvanceAddress();
		void RunDmaTransfer();
		void RunDmaFill(uint16_t value);
		void RunDmaCopy();
		void UpdateColor(uint32_t index);
		void UpdateAllColors();
		[[nodiscard]] uint32_t GetHCounterInternal(uint32_t& linearPixel) const;
		[[nodiscard]] uint16_t ComputeHVCounter() const;

		void RenderLine(uint32_t line);
		void RenderPlaneLine(uint8_t* buffer, uint32_t planeIndex, uint32_t line, uint32_t width) const;
		void RenderWindowLine(uint8_t* buffer, uint32_t line, uint32_t start, uint32_t end) const;
		void RenderSpriteLine(uint8_t* buffer, uint32_t line, uint32_t width);
		void GetWindowRange(uint32_t line, uint32_t width, uint32_t& start, uint32_t& end) const;
		void DecodeTileRow(uint8_t* destination, uint32_t address, uint8_t attributes, bool flipHorizontal) const;

	private:
		VdpBus* m_Bus = nullptr;
		VideoStandard m_Standard = VideoStandard::NTSC;

		std::vector<uint8_t> m_VRAM;             // big-endian words, as the 68000 sees them
		std::array<uint16_t, CRAMSize> m_CRAM{};
		std::array<uint16_t, VSRAMSize> m_VSRAM{};
		std::array<uint8_t, RegisterCount> m_Registers{};

		// Control port latch.
		uint8_t m_Code = 0;                      // CD5-CD0
		uint16_t m_Address = 0;
		bool m_WritePending = false;             // first command word received, waiting for the second
		bool m_DmaFillPending = false;           // VRAM fill armed, waiting for the data write
		uint16_t m_ReadBuffer = 0;

		bool m_HVLatched = false;
		uint16_t m_HVLatch = 0;

		bool m_VIntPending = false;
		bool m_HIntPending = false;
		bool m_SpriteOverflow = false;
		bool m_SpriteCollision = false;
		bool m_OddFrame = false;
		bool m_VBlank = false;
		bool m_Z80Interrupt = false;
		// The previous line ran out of sprite pixels; this arms x=0 sprite masking for a first sprite.
		bool m_PreviousLineDotOverflow = false;

		uint32_t m_Line = 0;
		uint32_t m_LineClocks = 0;
		uint8_t m_HIntCounter = 0;

		std::array<bool, 4> m_LayerEnabled{ true, true, true, true };

		// Derived from CRAM: RGBA for [intensity * 64 + colour index].
		std::array<uint32_t, CRAMSize * 3> m_ColorLut{};
		std::vector<uint32_t> m_Framebuffer;
	};

}
