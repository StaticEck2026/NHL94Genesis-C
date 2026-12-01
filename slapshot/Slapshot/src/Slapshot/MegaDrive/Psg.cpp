#include "Slapshot/MegaDrive/Psg.h"

namespace Slapshot::MegaDrive {

	namespace {

		// MaxVolume * 10^(-n / 10): 2 dB per step, with step 15 fully off.
		constexpr std::array<int16_t, 16> c_VolumeTable =
		{
			8191, 6506, 5168, 4105, 3261, 2590, 2057, 1634,
			1298, 1031, 819, 651, 517, 411, 326, 0
		};

		// A period of 0 counts as 1 on the Sega variant.
		uint16_t GetEffectivePeriod(uint16_t period)
		{
			return period == 0 ? 1 : period;
		}

	}

	Psg::Psg()
	{
		Reset();
	}

	void Psg::Reset()
	{
		uint8_t muteMask = m_State.MuteMask;
		m_State = State();
		m_State.MuteMask = muteMask;
	}

	void Psg::Write(uint8_t value)
	{
		if (value & 0x80)
			m_State.Latch = (value >> 4) & 0x07;

		uint32_t channel = m_State.Latch >> 1;
		if (m_State.Latch & 1)
		{
			// Volume registers have 4 bits; a data byte rewrites them just like a latch byte.
			m_State.Attenuation[channel] = value & 0x0F;
		}
		else if (channel == 3)
		{
			// Any write to the noise register reseeds the shift register.
			m_State.NoiseControl = value & 0x07;
			m_State.NoiseShiftRegister = NoiseSeed;
		}
		else if (value & 0x80)
		{
			m_State.TonePeriod[channel] = static_cast<uint16_t>((m_State.TonePeriod[channel] & 0x3F0) | (value & 0x0F));
		}
		else
		{
			m_State.TonePeriod[channel] = static_cast<uint16_t>((m_State.TonePeriod[channel] & 0x00F) | ((value & 0x3F) << 4));
		}
	}

	void Psg::ShiftNoise()
	{
		uint16_t shiftRegister = m_State.NoiseShiftRegister;
		// White noise feeds back bit 0 XOR bit 3; periodic noise just recirculates bit 0.
		uint16_t feedback = (m_State.NoiseControl & 0x04) ? ((shiftRegister ^ (shiftRegister >> 3)) & 1) : (shiftRegister & 1);
		m_State.NoiseShiftRegister = static_cast<uint16_t>((shiftRegister >> 1) | (feedback << 15));
	}

	int16_t Psg::Clock()
	{
		bool tone3Rose = false;
		for (uint32_t channel = 0; channel < 3; channel++)
		{
			if (--m_State.ToneCounter[channel] == 0)
			{
				m_State.ToneCounter[channel] = GetEffectivePeriod(m_State.TonePeriod[channel]);
				m_State.ToneOutput[channel] = !m_State.ToneOutput[channel];
				if (channel == 2 && m_State.ToneOutput[channel])
					tone3Rose = true;
			}
		}

		// The noise divider produces a square wave like a tone channel; the shift register advances on
		// its rising edge. Rate 3 uses tone channel 3's output as that square wave instead.
		uint32_t noiseRate = m_State.NoiseControl & 0x03;
		if (--m_State.NoiseCounter == 0)
		{
			m_State.NoiseCounter = static_cast<uint16_t>(0x10u << (noiseRate == 3 ? 0 : noiseRate));
			m_State.NoiseClock = !m_State.NoiseClock;
			if (noiseRate != 3 && m_State.NoiseClock)
				ShiftNoise();
		}
		if (noiseRate == 3 && tone3Rose)
			ShiftNoise();

		int32_t output = 0;
		for (uint32_t channel = 0; channel < 3; channel++)
		{
			if (m_State.ToneOutput[channel] && !((m_State.MuteMask >> channel) & 1))
				output += c_VolumeTable[m_State.Attenuation[channel]];
		}
		if ((m_State.NoiseShiftRegister & 1) && !(m_State.MuteMask & 0x08))
			output += c_VolumeTable[m_State.Attenuation[3]];
		return static_cast<int16_t>(output);
	}

	void Psg::SetMuteMask(uint8_t mask)
	{
		m_State.MuteMask = mask & 0x0F;
	}

	uint16_t Psg::GetTonePeriod(uint32_t channel) const
	{
		SS_CORE_ASSERT(channel < 3, "PSG tone channel index out of range");
		return m_State.TonePeriod[channel];
	}

	uint8_t Psg::GetAttenuation(uint32_t channel) const
	{
		SS_CORE_ASSERT(channel < ChannelCount, "PSG channel index out of range");
		return m_State.Attenuation[channel];
	}

	int16_t Psg::GetVolume(uint8_t attenuation)
	{
		return c_VolumeTable[attenuation & 0x0F];
	}

}
