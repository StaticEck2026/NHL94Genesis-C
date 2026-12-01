#include "Slapshot/MegaDrive/SoundSystem.h"

#include <algorithm>

namespace Slapshot::MegaDrive {

	namespace {

		// The PSG sits about 6 dB under full-scale FM on the console's mixer; both are then
		// scaled so six loud FM channels plus the PSG stay inside [-1, 1].
		constexpr float c_FmGain = 0.8f / 32768.0f;
		constexpr float c_PsgGain = 0.4f / 32768.0f;
		// Pole of the DC blocker: about 5 Hz at 48 kHz.
		constexpr float c_DcPole = 0.9993f;

	}

	SoundSystem::SoundSystem(uint32_t masterClock)
		: m_YmResampler(masterClock, YmMasterClocksPerSample, OutputRate),
		  m_PsgResampler(masterClock, PsgMasterClocksPerSample, OutputRate)
	{
		Reset();
	}

	void SoundSystem::Reset()
	{
		m_Ym.Reset();
		m_Psg.Reset();
		m_YmResampler.Reset();
		m_PsgResampler.Reset();
		m_Time = 0;
		m_FrameStart = 0;
		m_NextYmSample = 0;
		m_NextPsgSample = 0;
		std::fill(std::begin(m_DcInput), std::end(m_DcInput), 0.0f);
		std::fill(std::begin(m_DcOutput), std::end(m_DcOutput), 0.0f);
	}

	void SoundSystem::RunTo(uint32_t time)
	{
		if (time <= m_Time)
			return;
		uint64_t end = m_FrameStart + time;

		while (m_NextYmSample < end)
		{
			int16_t left, right;
			m_Ym.Clock(left, right);
			m_YmResampler.Write(left, right);
			m_NextYmSample += YmMasterClocksPerSample;
		}
		while (m_NextPsgSample < end)
		{
			int16_t sample = m_Psg.Clock();
			m_PsgResampler.Write(sample, sample);
			m_NextPsgSample += PsgMasterClocksPerSample;
		}
		m_Time = time;

		// Keep the resamplers' output queues short.
		Drain();
	}

	void SoundSystem::Drain()
	{
		// Both resamplers produce the same number of 48 kHz frames for the same span of time,
		// give or take one; mix only what both have ready.
		size_t frames = std::min(m_YmResampler.GetAvailableFrameCount(), m_PsgResampler.GetAvailableFrameCount());
		if (frames == 0)
			return;

		m_Fm.resize(frames * 2);
		m_PsgSamples.resize(frames * 2);
		m_Mixed.resize(frames * 2);
		m_YmResampler.Read(m_Fm.data(), frames);
		m_PsgResampler.Read(m_PsgSamples.data(), frames);

		// The resamplers return int16 full scale as 1.0.
		float fmGain = c_FmGain * 32768.0f * m_FmVolume;
		float psgGain = c_PsgGain * 32768.0f * m_PsgVolume;
		for (size_t i = 0; i < frames * 2; i++)
		{
			float input = m_Fm[i] * fmGain + m_PsgSamples[i] * psgGain;
			size_t channel = i & 1;
			float output = input - m_DcInput[channel] + c_DcPole * m_DcOutput[channel];
			m_DcInput[channel] = input;
			m_DcOutput[channel] = output;
			m_Mixed[i] = std::clamp(output, -1.0f, 1.0f);
		}

		if (m_Output)
			m_Output->Write(m_Mixed.data(), static_cast<uint32_t>(frames));
		m_OutputFrames += frames;
	}

	void SoundSystem::WriteYm(uint32_t time, uint8_t port, uint8_t value)
	{
		RunTo(time);
		m_Ym.Write(port & 3, value);
	}

	uint8_t SoundSystem::ReadYmStatus(uint32_t time)
	{
		RunTo(time);
		return m_Ym.ReadStatus();
	}

	void SoundSystem::WritePsg(uint32_t time, uint8_t value)
	{
		RunTo(time);
		m_Psg.Write(value);
	}

	void SoundSystem::ResetYm(uint32_t time)
	{
		RunTo(time);
		// Reset() keeps the ladder and mute settings, which are host choices, not chip state.
		m_Ym.Reset();
	}

	void SoundSystem::EndFrame(uint32_t frameClocks)
	{
		RunTo(std::max(frameClocks, m_Time));
		m_FrameStart += std::max(frameClocks, m_Time);
		m_Time = 0;
	}

}
