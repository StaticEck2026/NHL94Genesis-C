#pragma once

#include "Slapshot/Core/Base.h"

#include <array>
#include <type_traits>

namespace Slapshot::MegaDrive {

	// Yamaha YM2612 (OPN2) FM synthesizer, emulated at output-sample granularity.
	//
	// One call to Clock() advances the chip by one sample period: 144 master clocks (24 internal cycles
	// of 6 master clocks each), about 53267 Hz on an NTSC machine. Everything that the real chip does
	// once per sample (phase generators, operator pipeline, channel accumulator, timer A, LFO divider)
	// happens once per Clock(); the envelope generator steps on every third call, as on hardware.
	//
	// Operators are numbered S1..S4 in signal-chain order (S1 is the feedback operator, S4 is always a
	// carrier). Register slots are in the chip's order S1, S3, S2, S4; the mapping is done on write.
	//
	// Output scaling: every channel is quantised to the chip's 9-bit DAC range (-256..255). The six
	// channels are summed and multiplied by OutputScale (21), so six channels at full volume peak at
	// 6 * 259 * 21 = 32634 with the ladder effect and 6 * 256 * 21 = 32256 without; no clipping is ever
	// needed. With the ladder effect enabled the output carries the real chip's DC offset (up to
	// 6 * 4 * 21 = 504 when silent); the Mega Drive removes it with coupling capacitors, and so should the
	// mixer that consumes this stream.
	class Ym2612
	{
	public:
		static constexpr uint32_t ChannelCount = 6;
		static constexpr uint32_t OperatorCount = 4;
		static constexpr int32_t OutputScale = 21;
		// How many Clock() calls the busy flag stays set after a data-port write. The real chip holds it
		// for 32 internal cycles (1.33 samples); at sample granularity that is rounded up to 2.
		static constexpr uint8_t BusySamples = 2;
		static constexpr uint16_t MaxAttenuation = 0x3FF;

		enum class EnvelopePhase : uint8_t
		{
			Attack = 0, Decay, Sustain, Release
		};

		struct OperatorState
		{
			// Register fields
			uint8_t Detune = 0;         // 3 bits, bit 2 is the sign
			uint8_t Multiple = 0;       // 4 bits
			uint8_t TotalLevel = 0;     // 7 bits, 0.75 dB per step
			uint8_t KeyScale = 0;       // 2 bits
			uint8_t AttackRate = 0;     // 5 bits
			uint8_t DecayRate = 0;      // 5 bits
			uint8_t SustainRate = 0;    // 5 bits
			uint8_t SustainLevel = 0;   // 4 bits
			uint8_t ReleaseRate = 0;    // 4 bits
			uint8_t SsgEg = 0;          // 4 bits: enable, attack (invert), alternate, hold
			bool AmEnable = false;

			// Running state
			bool KeyOn = false;         // key state from register 0x28
			bool CsmKeyOn = false;      // key state from a timer A overflow in CSM mode
			bool SsgInverted = false;
			EnvelopePhase Phase = EnvelopePhase::Release;
			uint16_t Attenuation = MaxAttenuation;   // 10 bits, 4.6 fixed point in units of 6 dB
			uint32_t PhaseCounter = 0;               // 20 bits
			std::array<int16_t, 2> Output = { 0, 0 }; // last two 14-bit outputs, newest first
		};

		struct ChannelState
		{
			std::array<OperatorState, OperatorCount> Operators;
			uint16_t FNumber = 0;       // 11 bits
			uint8_t Block = 0;          // 3 bits
			uint8_t Algorithm = 0;
			uint8_t Feedback = 0;
			uint8_t AmSensitivity = 0;
			uint8_t PmSensitivity = 0;
			bool PanLeft = true;
			bool PanRight = true;
			int16_t DelayedModulation = 0; // modulator output held over from the previous sample
			int16_t Output = 0;            // last 9-bit channel output, before DAC substitution and panning
		};

		// The complete state of the chip. Trivially copyable: save and restore by copying it.
		struct State
		{
			std::array<ChannelState, ChannelCount> Channels;
			std::array<std::array<uint8_t, 256>, 2> Registers = {};

			// Channel 3 special mode: per-operator frequencies for S1..S3 (S4 uses the channel frequency)
			std::array<uint16_t, 3> Channel3FNumber = {};
			std::array<uint8_t, 3> Channel3Block = {};
			uint8_t Channel3Mode = 0;          // register 0x27 bits 7-6

			uint8_t AddressLatch = 0;
			uint8_t PartLatch = 0;
			uint8_t FrequencyLatch = 0;        // 0xA4-0xA6 high byte waiting for 0xA0-0xA2
			uint8_t Channel3FrequencyLatch = 0; // 0xAC-0xAE high byte waiting for 0xA8-0xAA
			uint8_t BusyCounter = 0;

			uint16_t EnvelopeCounter = 1;      // 12 bits, never 0
			uint8_t EnvelopeDivider = 0;       // counts samples 0..2

			bool LfoEnabled = false;
			uint8_t LfoFrequency = 0;
			uint8_t LfoDivider = 0;
			uint8_t LfoCounter = 0;            // 7 bits

			uint16_t TimerAPeriod = 0;         // 10 bits
			uint16_t TimerACounter = 0;
			uint8_t TimerBPeriod = 0;
			uint16_t TimerBCounter = 0;
			uint8_t TimerBPrescaler = 0;       // counts samples 0..15
			bool TimerALoad = false;
			bool TimerBLoad = false;
			bool TimerAEnable = false;
			bool TimerBEnable = false;
			bool TimerAOverflow = false;
			bool TimerBOverflow = false;
			bool CsmKeyOffPending = false;

			bool DacEnabled = false;
			uint8_t DacData = 0x80;
			bool LadderEffect = true;
			uint8_t MuteMask = 0;
		};

		// Read-only snapshot of one channel for debuggers and tools.
		struct ChannelInfo
		{
			uint16_t FNumber = 0;
			uint8_t Block = 0;
			uint8_t Algorithm = 0;
			uint8_t Feedback = 0;
			uint8_t KeyOnMask = 0;      // bit n set: operator S(n+1) is keyed on
			bool PanLeft = false;
			bool PanRight = false;
			bool Muted = false;
			int16_t Output = 0;         // last 9-bit FM output of the channel (-256..255)
			std::array<uint16_t, OperatorCount> Attenuation = {}; // envelope attenuation per operator, 0..0x3FF
			std::array<EnvelopePhase, OperatorCount> Phase = {};
			std::array<int16_t, OperatorCount> OperatorOutput = {}; // last 14-bit output of each operator
			// Fundamental of each operator as a fraction of the sample rate (multiply by ~53267 for Hz).
			std::array<double, OperatorCount> FrequencyRatio = {};
		};
	public:
		Ym2612();

		void Reset();

		// port 0: address part I, 1: data part I, 2: address part II, 3: data part II (the A1/A0 lines).
		void Write(uint8_t port, uint8_t value);
		// bit 7 busy, bit 1 timer B overflow, bit 0 timer A overflow
		[[nodiscard]] uint8_t ReadStatus() const;

		// Advances the chip by one output sample period and produces one stereo sample.
		void Clock(int16_t& left, int16_t& right);

		// True while a timer overflow flag is set. Flags are only set when the timer's enable bit is.
		[[nodiscard]] bool IsInterruptAsserted() const;

		// The discrete YM2612's DAC crossover distortion; default on. Survives Reset().
		void SetLadderEffectEnabled(bool enabled);
		[[nodiscard]] bool IsLadderEffectEnabled() const { return m_State.LadderEffect; }

		// Debugging: bit n silences channel n+1 (bit 5 also silences the DAC). Survives Reset().
		void SetMuteMask(uint8_t mask);
		[[nodiscard]] uint8_t GetMuteMask() const { return m_State.MuteMask; }
		// Last value written to a register (part 0 or 1). The real chip cannot be read back.
		[[nodiscard]] uint8_t GetRegister(uint8_t part, uint8_t address) const;
		[[nodiscard]] ChannelInfo GetChannelInfo(uint32_t channel) const;

		[[nodiscard]] const State& GetState() const { return m_State; }
		void SetState(const State& state) { m_State = state; }
	private:
		void WriteRegister(uint8_t part, uint8_t address, uint8_t value);
		void WriteGlobalRegister(uint8_t address, uint8_t value);
		void WriteOperatorRegister(uint8_t part, uint8_t address, uint8_t value);
		void WriteChannelRegister(uint8_t part, uint8_t address, uint8_t value);

		void SetKeyState(uint32_t channel, uint32_t op, bool keyOn, bool csmKeyOn);
		void StartAttack(uint32_t channel, uint32_t op);

		void GetOperatorFrequency(uint32_t channel, uint32_t op, uint16_t& fnumber, uint8_t& block) const;
		[[nodiscard]] uint8_t GetKeyCode(uint32_t channel, uint32_t op) const;
		[[nodiscard]] uint8_t GetEnvelopeRate(uint32_t channel, uint32_t op, uint8_t rateParameter) const;
		[[nodiscard]] uint32_t GetPhaseIncrement(uint32_t channel, uint32_t op, bool withLfo) const;

		void UpdateSsgEg(uint32_t channel, uint32_t op);
		void UpdateEnvelope(uint32_t channel, uint32_t op);
		[[nodiscard]] uint16_t GetOperatorAttenuation(const ChannelState& channel, const OperatorState& op) const;
		[[nodiscard]] int16_t ClockChannel(uint32_t channel, bool envelopeTick);

		void ClockLfo();
		void ClockTimers();
	private:
		State m_State;
	};

	static_assert(std::is_trivially_copyable_v<Ym2612::State>);

}
