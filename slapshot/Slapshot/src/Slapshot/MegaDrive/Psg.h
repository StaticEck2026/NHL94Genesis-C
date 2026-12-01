#pragma once

#include "Slapshot/Core/Base.h"

#include <array>
#include <type_traits>

namespace Slapshot::MegaDrive {

	// Texas Instruments SN76489 programmable sound generator as integrated into the Mega Drive's VDP
	// (the "Sega variant"): 16-bit noise shift register with white-noise taps on bits 0 and 3, and a
	// tone period of 0 behaving as a period of 1 (the original TI part treats it as 0x400).
	//
	// One call to Clock() is one PSG sample period: 16 PSG clocks, 240 master clocks, about 223722 Hz
	// on an NTSC machine. A tone of period N toggles every N calls, so its frequency is rate / (2 * N).
	//
	// Output: each channel contributes its volume while its output is high and nothing while it is
	// low (unipolar, as on the chip), so a silent chip outputs exactly 0 and a channel whose tone is
	// too high to hear still carries its volume as a level, which is what sample playback through the
	// volume register relies on. Full volume is MaxVolume (8191) per channel; four channels sum to at
	// most 32764. The consumer is expected to remove DC, as the console's output stage does.
	class Psg
	{
	public:
		static constexpr uint32_t ChannelCount = 4;
		static constexpr int16_t MaxVolume = 8191;
		static constexpr uint16_t NoiseSeed = 0x8000;

		// The complete state of the chip. Trivially copyable: save and restore by copying it.
		struct State
		{
			std::array<uint16_t, 3> TonePeriod = {};      // 10 bits
			std::array<uint16_t, 3> ToneCounter = { 1, 1, 1 };
			std::array<bool, 3> ToneOutput = {};
			std::array<uint8_t, ChannelCount> Attenuation = { 15, 15, 15, 15 }; // 4 bits, 2 dB per step, 15 is off
			uint8_t NoiseControl = 0;                     // bit 2: white noise, bits 1-0: rate
			uint16_t NoiseCounter = 0x10;
			bool NoiseClock = false;                      // the divider output that clocks the shift register
			uint16_t NoiseShiftRegister = NoiseSeed;
			uint8_t Latch = 0;                            // bits 2-1: channel, bit 0: volume
			uint8_t MuteMask = 0;
		};
	public:
		Psg();

		// Silences all channels (attenuation 15), clears the tone periods and reseeds the noise register.
		void Reset();

		// One byte from the data port. Bit 7 set: latch byte (channel, tone/volume, low 4 data bits).
		// Bit 7 clear: data byte for the latched register (high 6 bits of a tone period, or 4 bits otherwise).
		void Write(uint8_t value);

		// Advances by one PSG sample period and returns the mixed output, 0..32764.
		int16_t Clock();

		// Debugging: bit n silences channel n (bit 3 is the noise channel). Survives Reset().
		void SetMuteMask(uint8_t mask);
		[[nodiscard]] uint8_t GetMuteMask() const { return m_State.MuteMask; }
		[[nodiscard]] uint16_t GetTonePeriod(uint32_t channel) const;
		[[nodiscard]] uint8_t GetAttenuation(uint32_t channel) const;
		[[nodiscard]] uint8_t GetNoiseControl() const { return m_State.NoiseControl; }
		[[nodiscard]] uint16_t GetNoiseShiftRegister() const { return m_State.NoiseShiftRegister; }
		// Linear amplitude of an attenuation setting (0..15).
		[[nodiscard]] static int16_t GetVolume(uint8_t attenuation);

		[[nodiscard]] const State& GetState() const { return m_State; }
		void SetState(const State& state) { m_State = state; }
	private:
		void ShiftNoise();
	private:
		State m_State;
	};

	static_assert(std::is_trivially_copyable_v<Psg::State>);

}
