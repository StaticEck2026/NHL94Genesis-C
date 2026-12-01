#include "Slapshot/MegaDrive/Ym2612.h"

#include <algorithm>
#include <cmath>

namespace Slapshot::MegaDrive {

	namespace {

		constexpr double c_Pi = 3.14159265358979323846;

		// The chip's two ROMs, generated from their known formulas.
		struct RomTables
		{
			// Quarter sine wave as attenuation: -log2(sin) in 4.8 fixed point (12 bits).
			std::array<uint16_t, 256> LogSine;
			// 2^(x/256) mantissa without its leading one, 10 bits.
			std::array<uint16_t, 256> Exponent;

			RomTables()
			{
				for (uint32_t i = 0; i < 256; i++)
				{
					double sine = std::sin((static_cast<double>(i) + 0.5) * c_Pi / 512.0);
					LogSine[i] = static_cast<uint16_t>(std::lround(-std::log2(sine) * 256.0));
					Exponent[i] = static_cast<uint16_t>(std::lround((std::pow(2.0, static_cast<double>(i) / 256.0) - 1.0) * 1024.0));
				}
			}
		};

		const RomTables& GetRomTables()
		{
			static const RomTables s_Tables;
			return s_Tables;
		}

		// Register slot order is S1, S3, S2, S4.
		constexpr std::array<uint8_t, 4> c_RegisterSlotToOperator = { 0, 2, 1, 3 };

		// Detune phase increment offsets by key code (block and top F-number bits) and detune magnitude.
		constexpr uint8_t c_DetuneTable[32][4] =
		{
			{ 0, 0, 1, 2 },   { 0, 0, 1, 2 },   { 0, 0, 1, 2 },   { 0, 0, 1, 2 },
			{ 0, 1, 2, 2 },   { 0, 1, 2, 3 },   { 0, 1, 2, 3 },   { 0, 1, 2, 3 },
			{ 0, 1, 2, 4 },   { 0, 1, 3, 4 },   { 0, 1, 3, 4 },   { 0, 1, 3, 5 },
			{ 0, 2, 4, 5 },   { 0, 2, 4, 6 },   { 0, 2, 4, 6 },   { 0, 2, 5, 7 },
			{ 0, 2, 5, 8 },   { 0, 3, 6, 8 },   { 0, 3, 6, 9 },   { 0, 3, 7, 10 },
			{ 0, 4, 8, 11 },  { 0, 4, 8, 12 },  { 0, 4, 9, 13 },  { 0, 5, 10, 14 },
			{ 0, 5, 11, 16 }, { 0, 6, 12, 17 }, { 0, 6, 13, 19 }, { 0, 7, 14, 20 },
			{ 0, 8, 16, 22 }, { 0, 8, 16, 22 }, { 0, 8, 16, 22 }, { 0, 8, 16, 22 }
		};

		// Vibrato depth by PM sensitivity and quarter-wave step, in quarters of the F-number's top seven
		// bits (4 = 1.0). Sensitivities 6 and 7 use row 5 doubled and quadrupled.
		constexpr uint8_t c_PhaseModulationTable[6][8] =
		{
			{ 0, 0, 0, 0, 0, 0, 0, 0 },
			{ 0, 0, 0, 0, 1, 1, 1, 1 },
			{ 0, 0, 0, 1, 1, 1, 2, 2 },
			{ 0, 0, 1, 1, 2, 2, 3, 3 },
			{ 0, 0, 1, 2, 2, 2, 3, 4 },
			{ 0, 0, 2, 3, 4, 4, 5, 6 }
		};

		// Samples per LFO step for the eight LFO frequencies; one LFO cycle is 128 steps.
		constexpr std::array<uint8_t, 8> c_LfoDivider = { 108, 77, 71, 67, 62, 44, 8, 5 };

		// Right shift applied to the 0..126 LFO AM value: 0 dB, 1.4 dB, 5.9 dB, 11.8 dB.
		constexpr std::array<uint8_t, 4> c_AmShift = { 8, 3, 1, 0 };

		// Envelope increment patterns over eight consecutive updates.
		constexpr uint8_t c_SlowIncrement[4][8] =
		{
			{ 0, 1, 0, 1, 0, 1, 0, 1 },
			{ 0, 1, 0, 1, 1, 1, 0, 1 },
			{ 0, 1, 1, 1, 0, 1, 1, 1 },
			{ 0, 1, 1, 1, 1, 1, 1, 1 }
		};
		constexpr uint8_t c_FastIncrement[4][8] =
		{
			{ 1, 1, 1, 1, 1, 1, 1, 1 },
			{ 1, 1, 1, 2, 1, 1, 1, 2 },
			{ 1, 2, 1, 2, 1, 2, 1, 2 },
			{ 1, 2, 2, 2, 1, 2, 2, 2 }
		};

		// Rates below 48 update every 2^shift envelope ticks; faster rates update on every tick.
		uint8_t GetEnvelopeShift(uint8_t rate)
		{
			return rate < 48 ? static_cast<uint8_t>(11 - (rate >> 2)) : 0;
		}

		uint8_t GetEnvelopeIncrement(uint8_t rate, uint8_t step)
		{
			if (rate < 2)
				return 0;
			if (rate < 48)
			{
				// Hardware quirk: rates 2..5 all use the first pattern (rate 5 would be expected to use the second).
				uint8_t row = rate < 6 ? 0 : (rate & 3);
				return c_SlowIncrement[row][step];
			}
			if (rate >= 60)
				return 8;
			return static_cast<uint8_t>(c_FastIncrement[rate & 3][step] << ((rate - 48) >> 2));
		}

		uint8_t ComputeKeyCode(uint16_t fnumber, uint8_t block)
		{
			uint32_t f11 = (fnumber >> 10) & 1;
			uint32_t f10 = (fnumber >> 9) & 1;
			uint32_t f9 = (fnumber >> 8) & 1;
			uint32_t f8 = (fnumber >> 7) & 1;
			uint32_t n3 = (f11 & (f10 | f9 | f8)) | ((f11 ^ 1) & f10 & f9 & f8);
			return static_cast<uint8_t>((block << 2) | (f11 << 1) | n3);
		}

		uint16_t GetSustainAttenuation(uint8_t sustainLevel)
		{
			// 3 dB per step; the last step jumps to 93 dB.
			return sustainLevel == 15 ? 0x3E0 : static_cast<uint16_t>(sustainLevel << 5);
		}

		int32_t ClampTo14Bits(int32_t value)
		{
			return std::clamp(value, -8192, 8191);
		}

		// One operator: phase (10 bits, already modulated) and envelope attenuation (10 bits) to a signed 14-bit sample.
		int16_t ComputeOperatorOutput(const RomTables& tables, uint32_t phase, uint32_t attenuation)
		{
			uint32_t index = phase & 0xFF;
			if (phase & 0x100)
				index ^= 0xFF;
			uint32_t total = tables.LogSine[index] + (attenuation << 2);
			uint32_t shift = total >> 8;
			if (shift >= 13)
				return 0;
			int32_t magnitude = static_cast<int32_t>(((tables.Exponent[(total & 0xFF) ^ 0xFF] | 0x400u) << 2) >> shift);
			return static_cast<int16_t>((phase & 0x200) ? -magnitude : magnitude);
		}

	}

	Ym2612::Ym2612()
	{
		Reset();
	}

	void Ym2612::Reset()
	{
		bool ladderEffect = m_State.LadderEffect;
		uint8_t muteMask = m_State.MuteMask;
		m_State = State();
		m_State.LadderEffect = ladderEffect;
		m_State.MuteMask = muteMask;
		// Both speakers are enabled after reset; the register image reflects that.
		for (uint32_t part = 0; part < 2; part++)
		{
			for (uint32_t channel = 0; channel < 3; channel++)
				m_State.Registers[part][0xB4 + channel] = 0xC0;
		}
	}

	void Ym2612::Write(uint8_t port, uint8_t value)
	{
		if ((port & 1) == 0)
		{
			m_State.AddressLatch = value;
			m_State.PartLatch = (port >> 1) & 1;
			return;
		}

		// The data ports are not distinguished by the chip: data goes to the part selected by the most
		// recent address write, whichever of the two data ports is used.
		m_State.BusyCounter = BusySamples;
		WriteRegister(m_State.PartLatch, m_State.AddressLatch, value);
	}

	uint8_t Ym2612::ReadStatus() const
	{
		uint8_t status = 0;
		if (m_State.BusyCounter != 0)
			status |= 0x80;
		if (m_State.TimerBOverflow)
			status |= 0x02;
		if (m_State.TimerAOverflow)
			status |= 0x01;
		return status;
	}

	bool Ym2612::IsInterruptAsserted() const
	{
		return m_State.TimerAOverflow || m_State.TimerBOverflow;
	}

	void Ym2612::SetLadderEffectEnabled(bool enabled)
	{
		m_State.LadderEffect = enabled;
	}

	void Ym2612::SetMuteMask(uint8_t mask)
	{
		m_State.MuteMask = mask & 0x3F;
	}

	uint8_t Ym2612::GetRegister(uint8_t part, uint8_t address) const
	{
		return m_State.Registers[part & 1][address];
	}

	Ym2612::ChannelInfo Ym2612::GetChannelInfo(uint32_t channel) const
	{
		SS_CORE_ASSERT(channel < ChannelCount, "YM2612 channel index out of range");
		const ChannelState& state = m_State.Channels[channel];

		ChannelInfo info;
		info.FNumber = state.FNumber;
		info.Block = state.Block;
		info.Algorithm = state.Algorithm;
		info.Feedback = state.Feedback;
		info.PanLeft = state.PanLeft;
		info.PanRight = state.PanRight;
		info.Muted = (m_State.MuteMask >> channel) & 1;
		info.Output = state.Output;
		for (uint32_t op = 0; op < OperatorCount; op++)
		{
			const OperatorState& operatorState = state.Operators[op];
			if (operatorState.KeyOn || operatorState.CsmKeyOn)
				info.KeyOnMask |= static_cast<uint8_t>(1u << op);
			info.Attenuation[op] = operatorState.Attenuation;
			info.Phase[op] = operatorState.Phase;
			info.OperatorOutput[op] = operatorState.Output[0];
			info.FrequencyRatio[op] = static_cast<double>(GetPhaseIncrement(channel, op, false)) / 1048576.0;
		}
		return info;
	}

	void Ym2612::WriteRegister(uint8_t part, uint8_t address, uint8_t value)
	{
		if (address < 0x30)
		{
			// The global registers exist in part I only.
			if (part == 0)
			{
				m_State.Registers[0][address] = value;
				WriteGlobalRegister(address, value);
			}
			return;
		}

		m_State.Registers[part][address] = value;
		if (address < 0xA0)
			WriteOperatorRegister(part, address, value);
		else
			WriteChannelRegister(part, address, value);
	}

	void Ym2612::WriteGlobalRegister(uint8_t address, uint8_t value)
	{
		switch (address)
		{
			case 0x22:
			{
				m_State.LfoEnabled = (value & 0x08) != 0;
				m_State.LfoFrequency = value & 0x07;
				if (!m_State.LfoEnabled)
				{
					// A disabled LFO is held in its reset state.
					m_State.LfoCounter = 0;
					m_State.LfoDivider = 0;
				}
				break;
			}
			case 0x24:
			{
				m_State.TimerAPeriod = static_cast<uint16_t>((m_State.TimerAPeriod & 0x003) | (value << 2));
				break;
			}
			case 0x25:
			{
				m_State.TimerAPeriod = static_cast<uint16_t>((m_State.TimerAPeriod & 0x3FC) | (value & 0x03));
				break;
			}
			case 0x26:
			{
				m_State.TimerBPeriod = value;
				break;
			}
			case 0x27:
			{
				bool loadA = (value & 0x01) != 0;
				bool loadB = (value & 0x02) != 0;
				// A counter is loaded from its period register when its load bit goes from 0 to 1.
				if (loadA && !m_State.TimerALoad)
					m_State.TimerACounter = m_State.TimerAPeriod;
				if (loadB && !m_State.TimerBLoad)
					m_State.TimerBCounter = m_State.TimerBPeriod;
				m_State.TimerALoad = loadA;
				m_State.TimerBLoad = loadB;
				m_State.TimerAEnable = (value & 0x04) != 0;
				m_State.TimerBEnable = (value & 0x08) != 0;
				if (value & 0x10)
					m_State.TimerAOverflow = false;
				if (value & 0x20)
					m_State.TimerBOverflow = false;
				m_State.Channel3Mode = value >> 6;
				break;
			}
			case 0x28:
			{
				uint32_t select = value & 0x07;
				if ((select & 3) == 3)
					break;
				uint32_t channel = (select & 3) + ((select & 4) ? 3 : 0);
				for (uint32_t op = 0; op < OperatorCount; op++)
				{
					bool keyOn = (value & (0x10u << op)) != 0;
					SetKeyState(channel, op, keyOn, m_State.Channels[channel].Operators[op].CsmKeyOn);
				}
				break;
			}
			case 0x2A:
			{
				m_State.DacData = value;
				break;
			}
			case 0x2B:
			{
				m_State.DacEnabled = (value & 0x80) != 0;
				break;
			}
			default:
				break;
		}
	}

	void Ym2612::WriteOperatorRegister(uint8_t part, uint8_t address, uint8_t value)
	{
		uint32_t channelInPart = address & 3;
		if (channelInPart == 3)
			return;

		OperatorState& op = m_State.Channels[channelInPart + part * 3].Operators[c_RegisterSlotToOperator[(address >> 2) & 3]];
		switch (address & 0xF0)
		{
			case 0x30:
			{
				op.Detune = (value >> 4) & 0x07;
				op.Multiple = value & 0x0F;
				break;
			}
			case 0x40:
			{
				op.TotalLevel = value & 0x7F;
				break;
			}
			case 0x50:
			{
				op.KeyScale = value >> 6;
				op.AttackRate = value & 0x1F;
				break;
			}
			case 0x60:
			{
				op.AmEnable = (value & 0x80) != 0;
				op.DecayRate = value & 0x1F;
				break;
			}
			case 0x70:
			{
				op.SustainRate = value & 0x1F;
				break;
			}
			case 0x80:
			{
				op.SustainLevel = value >> 4;
				op.ReleaseRate = value & 0x0F;
				break;
			}
			case 0x90:
			{
				op.SsgEg = value & 0x0F;
				break;
			}
			default:
				break;
		}
	}

	void Ym2612::WriteChannelRegister(uint8_t part, uint8_t address, uint8_t value)
	{
		uint32_t channelInPart = address & 3;
		if (channelInPart == 3)
			return;

		ChannelState& channel = m_State.Channels[channelInPart + part * 3];
		switch (address & 0xFC)
		{
			case 0xA0:
			{
				// Writing the low byte commits the latched high byte with it.
				channel.FNumber = static_cast<uint16_t>(((m_State.FrequencyLatch & 0x07) << 8) | value);
				channel.Block = (m_State.FrequencyLatch >> 3) & 0x07;
				break;
			}
			case 0xA4:
			{
				m_State.FrequencyLatch = value & 0x3F;
				break;
			}
			case 0xA8:
			{
				// Channel 3 operator frequencies exist in part I only: 0xA9 is S1, 0xAA is S2, 0xA8 is S3.
				if (part != 0)
					break;
				static constexpr std::array<uint8_t, 3> c_SlotToOperator = { 2, 0, 1 };
				uint32_t op = c_SlotToOperator[channelInPart];
				m_State.Channel3FNumber[op] = static_cast<uint16_t>(((m_State.Channel3FrequencyLatch & 0x07) << 8) | value);
				m_State.Channel3Block[op] = (m_State.Channel3FrequencyLatch >> 3) & 0x07;
				break;
			}
			case 0xAC:
			{
				if (part == 0)
					m_State.Channel3FrequencyLatch = value & 0x3F;
				break;
			}
			case 0xB0:
			{
				channel.Feedback = (value >> 3) & 0x07;
				channel.Algorithm = value & 0x07;
				break;
			}
			case 0xB4:
			{
				channel.PanLeft = (value & 0x80) != 0;
				channel.PanRight = (value & 0x40) != 0;
				channel.AmSensitivity = (value >> 4) & 0x03;
				channel.PmSensitivity = value & 0x07;
				break;
			}
			default:
				break;
		}
	}

	void Ym2612::SetKeyState(uint32_t channel, uint32_t op, bool keyOn, bool csmKeyOn)
	{
		OperatorState& state = m_State.Channels[channel].Operators[op];
		bool wasOn = state.KeyOn || state.CsmKeyOn;
		state.KeyOn = keyOn;
		state.CsmKeyOn = csmKeyOn;
		bool isOn = keyOn || csmKeyOn;

		if (isOn && !wasOn)
		{
			state.PhaseCounter = 0;
			state.SsgInverted = false;
			StartAttack(channel, op);
		}
		else if (!isOn && wasOn)
		{
			// Releasing while the SSG-EG output is inverted continues from the level that was being heard.
			if ((state.SsgEg & 0x08) && (state.SsgInverted != ((state.SsgEg & 0x04) != 0)))
				state.Attenuation = static_cast<uint16_t>((0x200 - state.Attenuation) & MaxAttenuation);
			state.Phase = EnvelopePhase::Release;
		}
	}

	void Ym2612::StartAttack(uint32_t channel, uint32_t op)
	{
		OperatorState& state = m_State.Channels[channel].Operators[op];
		// The two fastest attack rates have no curve: attenuation drops to zero at once.
		if (GetEnvelopeRate(channel, op, state.AttackRate) >= 62)
		{
			state.Attenuation = 0;
			state.Phase = state.SustainLevel == 0 ? EnvelopePhase::Sustain : EnvelopePhase::Decay;
		}
		else
		{
			state.Phase = EnvelopePhase::Attack;
		}
	}

	void Ym2612::GetOperatorFrequency(uint32_t channel, uint32_t op, uint16_t& fnumber, uint8_t& block) const
	{
		// In the special and CSM modes channel 3's first three operators have their own frequency registers.
		if (channel == 2 && m_State.Channel3Mode != 0 && op < 3)
		{
			fnumber = m_State.Channel3FNumber[op];
			block = m_State.Channel3Block[op];
			return;
		}
		fnumber = m_State.Channels[channel].FNumber;
		block = m_State.Channels[channel].Block;
	}

	uint8_t Ym2612::GetKeyCode(uint32_t channel, uint32_t op) const
	{
		uint16_t fnumber;
		uint8_t block;
		GetOperatorFrequency(channel, op, fnumber, block);
		return ComputeKeyCode(fnumber, block);
	}

	uint8_t Ym2612::GetEnvelopeRate(uint32_t channel, uint32_t op, uint8_t rateParameter) const
	{
		if (rateParameter == 0)
			return 0;
		const OperatorState& state = m_State.Channels[channel].Operators[op];
		uint32_t rate = rateParameter * 2u + (GetKeyCode(channel, op) >> (3 - state.KeyScale));
		return static_cast<uint8_t>(std::min<uint32_t>(rate, 63));
	}

	uint32_t Ym2612::GetPhaseIncrement(uint32_t channel, uint32_t op, bool withLfo) const
	{
		const ChannelState& channelState = m_State.Channels[channel];
		const OperatorState& state = channelState.Operators[op];
		uint16_t fnumber;
		uint8_t block;
		GetOperatorFrequency(channel, op, fnumber, block);

		// Vibrato works on the F-number with one extra bit of precision.
		uint32_t fnumber12 = static_cast<uint32_t>(fnumber) << 1;
		if (withLfo && channelState.PmSensitivity != 0)
		{
			uint32_t lfoStep = (m_State.LfoCounter >> 2) & 0x1F;
			uint32_t quarter = lfoStep & 0x0F;
			if (quarter & 0x08)
				quarter ^= 0x0F;

			uint32_t sensitivity = channelState.PmSensitivity;
			uint32_t depth = c_PhaseModulationTable[std::min<uint32_t>(sensitivity, 5)][quarter];
			// The chip builds the offset from shifted copies of the F-number's top seven bits, so each term truncates separately.
			uint32_t top = fnumber >> 4;
			uint32_t delta = 0;
			if (depth & 4)
				delta += top;
			if (depth & 2)
				delta += top >> 1;
			if (depth & 1)
				delta += top >> 2;
			if (sensitivity > 5)
				delta <<= sensitivity - 5;
			delta >>= 2;

			if (lfoStep & 0x10)
				fnumber12 -= delta;
			else
				fnumber12 += delta;
			fnumber12 &= 0xFFF;
		}

		uint32_t increment = (fnumber12 << block) >> 2;

		uint32_t detune = c_DetuneTable[ComputeKeyCode(fnumber, block)][state.Detune & 3];
		if (state.Detune & 4)
			increment -= detune;
		else
			increment += detune;
		// 17-bit arithmetic: a negative detune on a very low frequency wraps to a very high one, as on hardware.
		increment &= 0x1FFFF;

		increment = state.Multiple == 0 ? increment >> 1 : increment * state.Multiple;
		return increment & 0xFFFFF;
	}

	void Ym2612::UpdateSsgEg(uint32_t channel, uint32_t op)
	{
		OperatorState& state = m_State.Channels[channel].Operators[op];
		if (!(state.SsgEg & 0x08) || state.Attenuation < 0x200 || state.Phase == EnvelopePhase::Release)
			return;

		// The envelope has reached the bottom of an SSG-EG segment (attenuation 0x200).
		bool attackBit = (state.SsgEg & 0x04) != 0;
		bool alternate = (state.SsgEg & 0x02) != 0;
		bool hold = (state.SsgEg & 0x01) != 0;
		if (hold)
		{
			if (alternate)
				state.SsgInverted = true;
			// Holding low: when the output is not inverted the operator goes silent.
			if (state.Phase != EnvelopePhase::Attack && state.SsgInverted == attackBit)
				state.Attenuation = MaxAttenuation;
		}
		else
		{
			if (alternate)
				state.SsgInverted = !state.SsgInverted;
			else
				state.PhaseCounter = 0;
			if (state.Phase != EnvelopePhase::Attack)
				StartAttack(channel, op);
		}
	}

	void Ym2612::UpdateEnvelope(uint32_t channel, uint32_t op)
	{
		OperatorState& state = m_State.Channels[channel].Operators[op];

		if (state.Phase == EnvelopePhase::Attack && state.Attenuation == 0)
			state.Phase = EnvelopePhase::Decay;
		if (state.Phase == EnvelopePhase::Decay && state.Attenuation >= GetSustainAttenuation(state.SustainLevel))
			state.Phase = EnvelopePhase::Sustain;

		uint8_t rateParameter = 0;
		switch (state.Phase)
		{
			case EnvelopePhase::Attack:  rateParameter = state.AttackRate; break;
			case EnvelopePhase::Decay:   rateParameter = state.DecayRate; break;
			case EnvelopePhase::Sustain: rateParameter = state.SustainRate; break;
			case EnvelopePhase::Release: rateParameter = static_cast<uint8_t>(state.ReleaseRate * 2 + 1); break;
		}

		uint8_t rate = GetEnvelopeRate(channel, op, rateParameter);
		uint8_t shift = GetEnvelopeShift(rate);
		if (m_State.EnvelopeCounter & ((1u << shift) - 1))
			return;
		uint8_t increment = GetEnvelopeIncrement(rate, (m_State.EnvelopeCounter >> shift) & 7);

		if (state.Phase == EnvelopePhase::Attack)
		{
			// Exponential approach to zero attenuation: the step is proportional to the remaining distance.
			int32_t attenuation = state.Attenuation;
			attenuation += (~attenuation * increment) >> 4;
			state.Attenuation = static_cast<uint16_t>(std::max(attenuation, 0));
			return;
		}

		uint32_t attenuation = state.Attenuation;
		if (state.SsgEg & 0x08)
		{
			// SSG-EG envelopes run four times as fast and stop at the 0x200 midpoint.
			if (attenuation < 0x200)
				attenuation += 4u * increment;
			if (state.Phase == EnvelopePhase::Release && attenuation >= 0x200)
				attenuation = MaxAttenuation;
		}
		else
		{
			attenuation += increment;
		}
		state.Attenuation = static_cast<uint16_t>(std::min<uint32_t>(attenuation, MaxAttenuation));
	}

	uint16_t Ym2612::GetOperatorAttenuation(const ChannelState& channel, const OperatorState& op) const
	{
		uint32_t attenuation = op.Attenuation;
		if ((op.SsgEg & 0x08) && op.Phase != EnvelopePhase::Release && (op.SsgInverted != ((op.SsgEg & 0x04) != 0)))
			attenuation = (0x200 - attenuation) & MaxAttenuation;

		attenuation += static_cast<uint32_t>(op.TotalLevel) << 3;

		if (op.AmEnable)
		{
			// Inverted triangle, 0..126; a stopped LFO sits at step 0, which is the maximum.
			uint32_t am = (m_State.LfoCounter & 0x40) ? (m_State.LfoCounter & 0x3Fu) : ((m_State.LfoCounter ^ 0x3Fu) & 0x3Fu);
			attenuation += (am << 1) >> c_AmShift[channel.AmSensitivity];
		}
		return static_cast<uint16_t>(std::min<uint32_t>(attenuation, MaxAttenuation));
	}

	int16_t Ym2612::ClockChannel(uint32_t channelIndex, bool envelopeTick)
	{
		const RomTables& tables = GetRomTables();
		ChannelState& channel = m_State.Channels[channelIndex];

		std::array<uint32_t, OperatorCount> attenuation;
		std::array<uint32_t, OperatorCount> phase;
		for (uint32_t op = 0; op < OperatorCount; op++)
		{
			UpdateSsgEg(channelIndex, op);
			if (envelopeTick)
				UpdateEnvelope(channelIndex, op);
			OperatorState& state = channel.Operators[op];
			attenuation[op] = GetOperatorAttenuation(channel, state);
			phase[op] = state.PhaseCounter >> 10;
			state.PhaseCounter = (state.PhaseCounter + GetPhaseIncrement(channelIndex, op, true)) & 0xFFFFF;
		}

		// Modulation inputs are operator outputs halved (a full-scale modulator swings the phase by 8 pi).
		auto compute = [&](uint32_t op, int32_t modulation) -> int32_t
		{
			return ComputeOperatorOutput(tables, static_cast<uint32_t>(static_cast<int32_t>(phase[op]) + (modulation >> 1)) & 0x3FF, attenuation[op]);
		};

		// S1 modulates itself with the average of its last two outputs.
		OperatorState& s1State = channel.Operators[0];
		int32_t feedback = 0;
		if (channel.Feedback != 0)
			feedback = (s1State.Output[0] + s1State.Output[1]) >> (10 - channel.Feedback);
		int32_t s1 = ComputeOperatorOutput(tables, static_cast<uint32_t>(static_cast<int32_t>(phase[0]) + feedback) & 0x3FF, attenuation[0]);
		s1State.Output[1] = s1State.Output[0];
		s1State.Output[0] = static_cast<int16_t>(s1);

		// The chip computes the operators in the order S1, S3, S2, S4 and each result becomes available
		// two slots later. S3 therefore sees S2's and S1's outputs from the previous sample, and S4 sees
		// S2's output from the previous sample; `delayed` carries those values across samples.
		int32_t delayed = channel.DelayedModulation;
		int32_t s2 = 0;
		int32_t s3 = 0;
		int32_t s4 = 0;
		int32_t output = 0;
		switch (channel.Algorithm)
		{
			case 0:
			{
				s2 = compute(1, s1);
				s3 = compute(2, delayed);
				s4 = compute(3, s3);
				delayed = s2;
				output = s4;
				break;
			}
			case 1:
			{
				s2 = compute(1, 0);
				s3 = compute(2, delayed);
				s4 = compute(3, s3);
				delayed = s1 + s2;
				output = s4;
				break;
			}
			case 2:
			{
				s2 = compute(1, 0);
				s3 = compute(2, delayed);
				s4 = compute(3, s1 + s3);
				delayed = s2;
				output = s4;
				break;
			}
			case 3:
			{
				s2 = compute(1, s1);
				s3 = compute(2, 0);
				s4 = compute(3, delayed + s3);
				delayed = s2;
				output = s4;
				break;
			}
			case 4:
			{
				s2 = compute(1, s1);
				s3 = compute(2, 0);
				s4 = compute(3, s3);
				output = s2 + s4;
				break;
			}
			case 5:
			{
				s2 = compute(1, s1);
				s3 = compute(2, delayed);
				s4 = compute(3, s1);
				delayed = s1;
				output = s2 + s3 + s4;
				break;
			}
			case 6:
			{
				s2 = compute(1, s1);
				s3 = compute(2, 0);
				s4 = compute(3, 0);
				output = s2 + s3 + s4;
				break;
			}
			default:
			{
				s2 = compute(1, 0);
				s3 = compute(2, 0);
				s4 = compute(3, 0);
				output = s1 + s2 + s3 + s4;
				break;
			}
		}

		// At most the sum of two 14-bit outputs, which fits.
		channel.DelayedModulation = static_cast<int16_t>(delayed);
		channel.Operators[1].Output[0] = static_cast<int16_t>(s2);
		channel.Operators[2].Output[0] = static_cast<int16_t>(s3);
		channel.Operators[3].Output[0] = static_cast<int16_t>(s4);

		// The channel accumulator saturates at 14 bits; the DAC takes the top 9.
		channel.Output = static_cast<int16_t>(ClampTo14Bits(output) >> 5);
		return channel.Output;
	}

	void Ym2612::ClockLfo()
	{
		if (!m_State.LfoEnabled)
			return;
		if (++m_State.LfoDivider >= c_LfoDivider[m_State.LfoFrequency])
		{
			m_State.LfoDivider = 0;
			m_State.LfoCounter = (m_State.LfoCounter + 1) & 0x7F;
		}
	}

	void Ym2612::ClockTimers()
	{
		// Timer A ticks once per sample and overflows after 1024 - N samples.
		if (m_State.TimerALoad)
		{
			if (++m_State.TimerACounter >= 1024)
			{
				m_State.TimerACounter = m_State.TimerAPeriod;
				if (m_State.TimerAEnable)
					m_State.TimerAOverflow = true;

				// CSM: every timer A overflow keys channel 3's operators on for one sample.
				if (m_State.Channel3Mode == 2)
				{
					for (uint32_t op = 0; op < OperatorCount; op++)
						SetKeyState(2, op, m_State.Channels[2].Operators[op].KeyOn, true);
					m_State.CsmKeyOffPending = true;
				}
			}
		}

		// Timer B ticks once every 16 samples and overflows after 256 - N ticks. The divide-by-16
		// prescaler runs freely; loading the timer does not restart it.
		m_State.TimerBPrescaler = (m_State.TimerBPrescaler + 1) & 0x0F;
		if (m_State.TimerBPrescaler == 0 && m_State.TimerBLoad)
		{
			if (++m_State.TimerBCounter >= 256)
			{
				m_State.TimerBCounter = m_State.TimerBPeriod;
				if (m_State.TimerBEnable)
					m_State.TimerBOverflow = true;
			}
		}
	}

	void Ym2612::Clock(int16_t& left, int16_t& right)
	{
		if (m_State.CsmKeyOffPending)
		{
			m_State.CsmKeyOffPending = false;
			for (uint32_t op = 0; op < OperatorCount; op++)
				SetKeyState(2, op, m_State.Channels[2].Operators[op].KeyOn, false);
		}

		ClockLfo();

		// The envelope generator runs at a third of the sample rate. Its 12-bit counter skips zero.
		bool envelopeTick = false;
		if (++m_State.EnvelopeDivider >= 3)
		{
			m_State.EnvelopeDivider = 0;
			envelopeTick = true;
			if (++m_State.EnvelopeCounter >= 4096)
				m_State.EnvelopeCounter = 1;
		}

		int32_t mixLeft = 0;
		int32_t mixRight = 0;
		for (uint32_t channelIndex = 0; channelIndex < ChannelCount; channelIndex++)
		{
			// Channel 6's FM keeps running underneath the DAC; only its output is replaced.
			int32_t sample = ClockChannel(channelIndex, envelopeTick);
			if (channelIndex == 5 && m_State.DacEnabled)
				sample = (static_cast<int32_t>(m_State.DacData) - 0x80) * 2;
			if ((m_State.MuteMask >> channelIndex) & 1)
				continue;

			const ChannelState& channel = m_State.Channels[channelIndex];
			if (m_State.LadderEffect)
			{
				// The discrete YM2612 multiplexes the channels onto one DAC, four slots per channel. A
				// channel drives its sample (plus one for non-negative values) in one slot and only its
				// sign (+1 or -1) in the other three, or in all four when panned away. Summed over the
				// four slots this opens a gap of 7 steps between -1 and 0: the crossover ("ladder") distortion.
				int32_t sign = sample >= 0 ? 1 : -1;
				int32_t driven = sample >= 0 ? sample + 1 : sample;
				mixLeft += channel.PanLeft ? driven + 3 * sign : 4 * sign;
				mixRight += channel.PanRight ? driven + 3 * sign : 4 * sign;
			}
			else
			{
				if (channel.PanLeft)
					mixLeft += sample;
				if (channel.PanRight)
					mixRight += sample;
			}
		}

		left = static_cast<int16_t>(mixLeft * OutputScale);
		right = static_cast<int16_t>(mixRight * OutputScale);

		ClockTimers();

		if (m_State.BusyCounter != 0)
			m_State.BusyCounter--;
	}

}
