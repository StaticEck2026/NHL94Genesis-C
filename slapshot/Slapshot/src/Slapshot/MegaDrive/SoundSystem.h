#pragma once

#include "Slapshot/Audio/AudioStreamBuffer.h"
#include "Slapshot/Core/Base.h"
#include "Slapshot/MegaDrive/AudioResampler.h"
#include "Slapshot/MegaDrive/Psg.h"
#include "Slapshot/MegaDrive/Ym2612.h"

#include <vector>

namespace Slapshot::MegaDrive {

	// The console's two sound chips on one time line, measured in master clocks from the start
	// of the current frame. Writes are applied at the time they happen: the chips are first run
	// up to that time. EndFrame() finishes the frame and hands 48 kHz stereo to the mixer.
	class SoundSystem
	{
	public:
		static constexpr uint32_t YmMasterClocksPerSample = 7 * 144;
		static constexpr uint32_t PsgMasterClocksPerSample = 15 * 16;
		static constexpr uint32_t OutputRate = 48000;

		explicit SoundSystem(uint32_t masterClock = 53693175);

		void Reset();

		// `time` is master clocks since the start of the frame. Times earlier than the latest
		// write are treated as that time (the chips cannot run backwards).
		void WriteYm(uint32_t time, uint8_t port, uint8_t value);
		uint8_t ReadYmStatus(uint32_t time);
		void WritePsg(uint32_t time, uint8_t value);
		// Resets the YM2612 at `time` (the Z80's reset line also resets it).
		void ResetYm(uint32_t time);

		// Runs the chips to the end of a frame `frameClocks` long and starts the next frame.
		void EndFrame(uint32_t frameClocks);

		// Generated audio goes here (may be null to discard it).
		void SetOutput(const Ref<AudioStreamBuffer>& output) { m_Output = output; }
		const Ref<AudioStreamBuffer>& GetOutput() const { return m_Output; }

		// Relative levels; 1.0 = default.
		void SetFmVolume(float volume) { m_FmVolume = volume; }
		void SetPsgVolume(float volume) { m_PsgVolume = volume; }

		Ym2612& GetYm2612() { return m_Ym; }
		const Ym2612& GetYm2612() const { return m_Ym; }
		Psg& GetPsg() { return m_Psg; }
		const Psg& GetPsg() const { return m_Psg; }

		// Frames written to the output since construction (for tests and pacing).
		uint64_t GetOutputFrameCount() const { return m_OutputFrames; }
	private:
		void RunTo(uint32_t time);
		void Drain();
	private:
		Ym2612 m_Ym;
		Psg m_Psg;
		AudioResampler m_YmResampler;
		AudioResampler m_PsgResampler;
		Ref<AudioStreamBuffer> m_Output;

		// Clocks of the current frame already turned into samples, and the next sample times.
		uint32_t m_Time = 0;
		uint64_t m_NextYmSample = 0;
		uint64_t m_NextPsgSample = 0;
		uint64_t m_FrameStart = 0;

		float m_FmVolume = 1.0f;
		float m_PsgVolume = 1.0f;
		// One-pole DC blockers (the YM's ladder offset and the unipolar PSG).
		float m_DcInput[2] = {};
		float m_DcOutput[2] = {};
		std::vector<float> m_Fm;
		std::vector<float> m_PsgSamples;
		std::vector<float> m_Mixed;
		uint64_t m_OutputFrames = 0;
	};

}
