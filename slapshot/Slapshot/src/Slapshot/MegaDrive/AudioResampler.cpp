#include "Slapshot/MegaDrive/AudioResampler.h"

#include <algorithm>
#include <cmath>

namespace Slapshot::MegaDrive {

	namespace {

		constexpr double c_Pi = 3.14159265358979323846;
		// Kaiser window shape for roughly 80 dB of stop-band attenuation.
		constexpr double c_KaiserBeta = 7.857;
		constexpr double c_StopBandDecibels = 80.0;

		// Modified Bessel function of the first kind, order zero.
		double BesselI0(double x)
		{
			double sum = 1.0;
			double term = 1.0;
			for (uint32_t k = 1; k < 64; k++)
			{
				term *= (x / (2.0 * k)) * (x / (2.0 * k));
				sum += term;
				if (term < sum * 1e-17)
					break;
			}
			return sum;
		}

		double Sinc(double x)
		{
			if (std::abs(x) < 1e-12)
				return 1.0;
			return std::sin(c_Pi * x) / (c_Pi * x);
		}

	}

	AudioResampler::AudioResampler(uint64_t inputRateNumerator, uint64_t inputRateDenominator, uint32_t outputRate,
		uint32_t baseTaps, uint32_t outputCapacity)
	{
		SS_CORE_ASSERT(inputRateNumerator > 0 && inputRateDenominator > 0 && outputRate > 0, "AudioResampler rates must be positive");
		SS_CORE_ASSERT(baseTaps >= 4 && outputCapacity > 0, "AudioResampler filter length and queue capacity must be positive");

		// input periods per output period = inputRate / outputRate
		m_StepNumerator = std::max<uint64_t>(inputRateNumerator, 1);
		m_StepDenominator = std::max<uint64_t>(inputRateDenominator, 1) * std::max<uint32_t>(outputRate, 1);

		BuildFilter(std::max<uint32_t>(baseTaps, 4));

		m_HistoryLeft.assign(static_cast<size_t>(m_TapCount) * 2, 0.0f);
		m_HistoryRight.assign(static_cast<size_t>(m_TapCount) * 2, 0.0f);
		m_OutputCapacity = std::max<uint32_t>(outputCapacity, 1);
		m_Output.assign(m_OutputCapacity * 2, 0.0f);
		Reset();
	}

	void AudioResampler::BuildFilter(uint32_t baseTaps)
	{
		double ratio = static_cast<double>(m_StepNumerator) / static_cast<double>(m_StepDenominator);
		// The filter has to span the same number of periods of the lower rate in either direction, so
		// it grows with the ratio when converting downwards.
		double stretch = std::max(1.0, ratio);
		uint32_t taps = static_cast<uint32_t>(std::ceil(baseTaps * stretch));
		taps += taps & 1;
		m_TapCount = taps;

		// Kaiser's estimate of the transition width, as a fraction of the input rate. The stop band is
		// placed at the lower Nyquist frequency and the cutoff in the middle of the transition band.
		double transition = (c_StopBandDecibels - 7.95) / (14.36 * taps);
		double cutoff = 0.5 / stretch - transition / 2.0;

		m_Coefficients.assign(static_cast<size_t>(PhaseCount + 1) * taps, 0.0f);
		std::vector<double> phaseCoefficients(taps);
		double i0Beta = BesselI0(c_KaiserBeta);
		double centre = taps / 2.0 - 1.0;
		double halfWidth = taps / 2.0;
		for (uint32_t phase = 0; phase <= PhaseCount; phase++)
		{
			// The output instant lies between history taps (taps / 2 - 1) and (taps / 2).
			double fraction = static_cast<double>(phase) / PhaseCount;
			double sum = 0.0;
			for (uint32_t tap = 0; tap < taps; tap++)
			{
				double distance = static_cast<double>(tap) - centre - fraction;
				double window = 0.0;
				double position = distance / halfWidth;
				if (std::abs(position) < 1.0)
					window = BesselI0(c_KaiserBeta * std::sqrt(1.0 - position * position)) / i0Beta;
				phaseCoefficients[tap] = 2.0 * cutoff * Sinc(2.0 * cutoff * distance) * window;
				sum += phaseCoefficients[tap];
			}
			// Unity gain at DC for every phase, so a constant input gives exactly that constant.
			for (uint32_t tap = 0; tap < taps; tap++)
				m_Coefficients[static_cast<size_t>(phase) * taps + tap] = static_cast<float>(phaseCoefficients[tap] / sum);
		}
	}

	void AudioResampler::Reset()
	{
		std::fill(m_HistoryLeft.begin(), m_HistoryLeft.end(), 0.0f);
		std::fill(m_HistoryRight.begin(), m_HistoryRight.end(), 0.0f);
		m_HistoryPosition = 0;
		m_NextWindowStart = 0;
		m_Fraction = 0;
		m_InputFrames = 0;
		m_OutputFrames = 0;
		m_DroppedFrames = 0;
		m_OutputRead = 0;
		m_OutputCount = 0;
	}

	uint64_t AudioResampler::GetOutputFrameCount(uint64_t inputFrames) const
	{
		// Output frame k needs input frames floor(k * step) .. floor(k * step) + taps - 1, so it exists
		// once k * step < inputFrames - taps + 1.
		if (inputFrames < m_TapCount)
			return 0;
		uint64_t usable = inputFrames - m_TapCount + 1;
		// ceil(usable * denominator / numerator) without overflowing 64 bits
		uint64_t whole = usable / m_StepNumerator;
		uint64_t remainder = usable % m_StepNumerator;
		return whole * m_StepDenominator + (remainder * m_StepDenominator + m_StepNumerator - 1) / m_StepNumerator;
	}

	void AudioResampler::Write(int16_t left, int16_t right)
	{
		constexpr float c_Scale = 1.0f / 32768.0f;
		float leftSample = left * c_Scale;
		float rightSample = right * c_Scale;
		m_HistoryLeft[m_HistoryPosition] = leftSample;
		m_HistoryLeft[m_HistoryPosition + m_TapCount] = leftSample;
		m_HistoryRight[m_HistoryPosition] = rightSample;
		m_HistoryRight[m_HistoryPosition + m_TapCount] = rightSample;
		m_HistoryPosition = (m_HistoryPosition + 1) % m_TapCount;
		m_InputFrames++;

		// Every output frame whose window ends at the frame just written can be computed now. When
		// converting upwards that can be more than one.
		while (m_NextWindowStart + m_TapCount == m_InputFrames)
			ProduceFrame();
	}

	void AudioResampler::ProduceFrame()
	{
		// The history holds exactly the last m_TapCount input frames, oldest at m_HistoryPosition.
		const float* historyLeft = &m_HistoryLeft[m_HistoryPosition];
		const float* historyRight = &m_HistoryRight[m_HistoryPosition];

		// m_Fraction < m_StepDenominator <= 2^52 or so in practice, so the product stays inside 64 bits
		// for every realistic rate pair (denominator * output rate * 512 < 2^64).
		uint64_t scaled = m_Fraction * PhaseCount;
		uint32_t phase = static_cast<uint32_t>(scaled / m_StepDenominator);
		float blend = static_cast<float>(static_cast<double>(scaled % m_StepDenominator) / static_cast<double>(m_StepDenominator));
		const float* filterA = &m_Coefficients[static_cast<size_t>(phase) * m_TapCount];
		const float* filterB = filterA + m_TapCount;

		float leftA = 0.0f;
		float leftB = 0.0f;
		float rightA = 0.0f;
		float rightB = 0.0f;
		for (uint32_t tap = 0; tap < m_TapCount; tap++)
		{
			leftA += historyLeft[tap] * filterA[tap];
			leftB += historyLeft[tap] * filterB[tap];
			rightA += historyRight[tap] * filterA[tap];
			rightB += historyRight[tap] * filterB[tap];
		}

		if (m_OutputCount == m_OutputCapacity)
		{
			m_OutputRead = (m_OutputRead + 1) % m_OutputCapacity;
			m_OutputCount--;
			m_DroppedFrames++;
		}
		size_t writeIndex = (m_OutputRead + m_OutputCount) % m_OutputCapacity;
		m_Output[writeIndex * 2] = leftA + (leftB - leftA) * blend;
		m_Output[writeIndex * 2 + 1] = rightA + (rightB - rightA) * blend;
		m_OutputCount++;
		m_OutputFrames++;

		m_Fraction += m_StepNumerator;
		m_NextWindowStart += m_Fraction / m_StepDenominator;
		m_Fraction %= m_StepDenominator;
	}

	size_t AudioResampler::Read(float* interleaved, size_t maxFrames)
	{
		size_t frames = std::min(maxFrames, m_OutputCount);
		for (size_t frame = 0; frame < frames; frame++)
		{
			interleaved[frame * 2] = m_Output[m_OutputRead * 2];
			interleaved[frame * 2 + 1] = m_Output[m_OutputRead * 2 + 1];
			m_OutputRead = (m_OutputRead + 1) % m_OutputCapacity;
		}
		m_OutputCount -= frames;
		return frames;
	}

	size_t AudioResampler::Read(int16_t* interleaved, size_t maxFrames)
	{
		size_t frames = std::min(maxFrames, m_OutputCount);
		for (size_t frame = 0; frame < frames; frame++)
		{
			for (size_t side = 0; side < 2; side++)
			{
				float scaled = std::round(m_Output[m_OutputRead * 2 + side] * 32768.0f);
				interleaved[frame * 2 + side] = static_cast<int16_t>(std::clamp(scaled, -32768.0f, 32767.0f));
			}
			m_OutputRead = (m_OutputRead + 1) % m_OutputCapacity;
		}
		m_OutputCount -= frames;
		return frames;
	}

}
