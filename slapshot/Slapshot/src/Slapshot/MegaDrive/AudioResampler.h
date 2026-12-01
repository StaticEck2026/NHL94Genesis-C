#pragma once

#include "Slapshot/Core/Base.h"

#include <vector>

namespace Slapshot::MegaDrive {

	// Band-limited sample rate converter for the sound chips' native rates (YM2612 ~53267 Hz, PSG
	// ~223722 Hz) to a host rate such as 48000 Hz.
	//
	// A polyphase bank of Kaiser-windowed sinc filters (80 dB stop band) is built once for the rate
	// pair; the low-pass corner sits just under the lower of the two Nyquist frequencies, so content
	// that would alias when converting downwards is removed first. Each phase is normalised to unity DC
	// gain, and the output is interpolated linearly between the two nearest phases.
	//
	// The input rate is an exact fraction (the chips' rates are not whole numbers of hertz) and the
	// read position advances in integer arithmetic, so the conversion never drifts: after M input
	// frames exactly GetOutputFrameCount(M) output frames have been produced, for any M.
	//
	// The filter delays the signal by GetLatency() input frames. All memory is allocated by the
	// constructor; Write() and Read() never allocate.
	class AudioResampler
	{
	public:
		static constexpr uint32_t PhaseCount = 512;
		static constexpr uint32_t DefaultBaseTaps = 48;
		static constexpr uint32_t DefaultOutputCapacity = 8192;

		// Input rate in Hz is inputRateNumerator / inputRateDenominator (for example 53693175 / 1008
		// for an NTSC YM2612). baseTaps is the filter length measured in periods of the lower rate;
		// outputCapacity is the size of the output queue in frames.
		AudioResampler(uint64_t inputRateNumerator, uint64_t inputRateDenominator, uint32_t outputRate,
			uint32_t baseTaps = DefaultBaseTaps, uint32_t outputCapacity = DefaultOutputCapacity);

		// Clears the history and the output queue and rewinds the read position.
		void Reset();

		// Feeds one input frame. Output frames that become computable are appended to the output queue;
		// if the queue is full the oldest frames are discarded and counted in GetDroppedFrameCount().
		void Write(int16_t left, int16_t right);

		// Frames waiting in the output queue.
		[[nodiscard]] size_t GetAvailableFrameCount() const { return m_OutputCount; }
		// Copies up to maxFrames interleaved stereo frames out of the queue; returns the number of frames copied.
		// Float samples are scaled so that int16 full scale is 1.0 and are not clamped.
		size_t Read(float* interleaved, size_t maxFrames);
		// As Read(), rounded to int16 and saturated.
		size_t Read(int16_t* interleaved, size_t maxFrames);

		[[nodiscard]] uint32_t GetTapCount() const { return m_TapCount; }
		// Delay of the filter in input frames: output frame k is centred on input position k * ratio + latency.
		[[nodiscard]] uint32_t GetLatency() const { return m_TapCount / 2 - 1; }
		[[nodiscard]] uint64_t GetInputFrameCount() const { return m_InputFrames; }
		[[nodiscard]] uint64_t GetOutputFrameCount() const { return m_OutputFrames; }
		[[nodiscard]] uint64_t GetDroppedFrameCount() const { return m_DroppedFrames; }
		// The exact number of output frames produced once inputFrames input frames have been written.
		[[nodiscard]] uint64_t GetOutputFrameCount(uint64_t inputFrames) const;
	private:
		void BuildFilter(uint32_t baseTaps);
		void ProduceFrame();
	private:
		// One output period is m_StepNumerator / m_StepDenominator input periods.
		uint64_t m_StepNumerator = 1;
		uint64_t m_StepDenominator = 1;

		uint32_t m_TapCount = 0;
		// (PhaseCount + 1) filters of m_TapCount coefficients each; the last is the first shifted by one input frame.
		std::vector<float> m_Coefficients;

		// Input history, each channel stored twice back to back so a filter window is always contiguous.
		std::vector<float> m_HistoryLeft;
		std::vector<float> m_HistoryRight;
		uint32_t m_HistoryPosition = 0;

		// The next output frame starts at input frame m_NextWindowStart + m_Fraction / m_StepDenominator.
		uint64_t m_NextWindowStart = 0;
		uint64_t m_Fraction = 0;
		uint64_t m_InputFrames = 0;
		uint64_t m_OutputFrames = 0;
		uint64_t m_DroppedFrames = 0;

		std::vector<float> m_Output;   // ring of interleaved frames
		size_t m_OutputCapacity = 0;
		size_t m_OutputRead = 0;
		size_t m_OutputCount = 0;
	};

}
