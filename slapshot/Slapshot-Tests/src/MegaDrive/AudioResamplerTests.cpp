#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/AudioResampler.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {

	constexpr double c_Pi = 3.14159265358979323846;
	// NTSC master clock; the YM2612 samples at master / 144 / 7 and the PSG at master / 15 / 16.
	constexpr uint64_t c_MasterClock = 53693175;
	constexpr uint64_t c_YmDivider = 1008;
	constexpr uint64_t c_PsgDivider = 240;
	constexpr double c_YmRate = static_cast<double>(c_MasterClock) / c_YmDivider;
	constexpr double c_PsgRate = static_cast<double>(c_MasterClock) / c_PsgDivider;

	// Feeds a sine of the given frequency and amplitude on the left and its negative on the right,
	// and returns everything the resampler produced (interleaved).
	std::vector<float> ResampleSine(AudioResampler& resampler, double inputRate, double frequency, double amplitude, size_t inputFrames)
	{
		std::vector<float> output;
		float buffer[512];
		for (size_t i = 0; i < inputFrames; i++)
		{
			double value = amplitude * std::sin(2.0 * c_Pi * frequency * static_cast<double>(i) / inputRate);
			int16_t sample = static_cast<int16_t>(std::lround(value));
			resampler.Write(sample, static_cast<int16_t>(-sample));
			while (resampler.GetAvailableFrameCount() >= 256)
			{
				size_t frames = resampler.Read(buffer, 256);
				output.insert(output.end(), buffer, buffer + frames * 2);
			}
		}
		for (;;)
		{
			size_t frames = resampler.Read(buffer, 256);
			if (frames == 0)
				break;
			output.insert(output.end(), buffer, buffer + frames * 2);
		}
		return output;
	}

	std::vector<double> Channel(const std::vector<float>& interleaved, size_t side, size_t skipFrames)
	{
		std::vector<double> samples;
		for (size_t frame = skipFrames; frame * 2 + side < interleaved.size(); frame++)
			samples.push_back(interleaved[frame * 2 + side]);
		return samples;
	}

	double Rms(const std::vector<double>& samples)
	{
		double sum = 0.0;
		for (double sample : samples)
			sum += sample * sample;
		return std::sqrt(sum / static_cast<double>(samples.size()));
	}

	// Frequency in cycles per sample from the first and last interpolated upward zero crossings.
	double MeasureFrequency(const std::vector<double>& samples)
	{
		double first = 0.0;
		double last = 0.0;
		size_t crossings = 0;
		for (size_t i = 1; i < samples.size(); i++)
		{
			if (samples[i - 1] < 0.0 && samples[i] >= 0.0)
			{
				double time = static_cast<double>(i - 1) + samples[i - 1] / (samples[i - 1] - samples[i]);
				if (crossings == 0)
					first = time;
				last = time;
				crossings++;
			}
		}
		return crossings < 2 ? 0.0 : static_cast<double>(crossings - 1) / (last - first);
	}

	double Decibels(double ratio)
	{
		return 20.0 * std::log10(ratio);
	}

}

TEST_CASE("AudioResampler keeps the frequency and amplitude of a sine across the pass band")
{
	for (double frequency : { 100.0, 1000.0, 5000.0, 12000.0, 16000.0 })
	{
		CAPTURE(frequency);
		AudioResampler resampler(c_MasterClock, c_YmDivider, 48000);
		std::vector<float> output = ResampleSine(resampler, c_YmRate, frequency, 16384.0, 60000);
		std::vector<double> left = Channel(output, 0, 200);
		std::vector<double> right = Channel(output, 1, 200);

		CHECK(MeasureFrequency(left) * 48000.0 == doctest::Approx(frequency).epsilon(0.0005));
		CHECK(Rms(left) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.01));
		// The two channels are filtered identically and independently.
		REQUIRE(left.size() == right.size());
		for (size_t i = 0; i < left.size(); i++)
			REQUIRE(left[i] == -right[i]);
	}
}

TEST_CASE("AudioResampler output is a clean sine: distortion and noise are far below the signal")
{
	AudioResampler resampler(c_MasterClock, c_YmDivider, 48000);
	std::vector<double> left = Channel(ResampleSine(resampler, c_YmRate, 1000.0, 16384.0, 60000), 0, 200);

	// Subtract the best-fit 1 kHz sine and look at what remains.
	double sineSum = 0.0;
	double cosineSum = 0.0;
	for (size_t i = 0; i < left.size(); i++)
	{
		double angle = 2.0 * c_Pi * 1000.0 * static_cast<double>(i) / 48000.0;
		sineSum += left[i] * std::sin(angle);
		cosineSum += left[i] * std::cos(angle);
	}
	double a = 2.0 * sineSum / static_cast<double>(left.size());
	double b = 2.0 * cosineSum / static_cast<double>(left.size());
	std::vector<double> residual;
	for (size_t i = 0; i < left.size(); i++)
	{
		double angle = 2.0 * c_Pi * 1000.0 * static_cast<double>(i) / 48000.0;
		residual.push_back(left[i] - a * std::sin(angle) - b * std::cos(angle));
	}
	CHECK(Decibels(Rms(residual) / Rms(left)) < -60.0);
}

TEST_CASE("AudioResampler preserves DC exactly")
{
	AudioResampler resampler(c_MasterClock, c_YmDivider, 48000);
	for (uint32_t i = 0; i < 5000; i++)
		resampler.Write(12345, -20000);

	// Skip the frames computed while the filter was still filling up.
	std::vector<float> floats(4000 * 2);
	size_t frames = resampler.Read(floats.data(), 4000);
	REQUIRE(frames == 4000);
	for (size_t frame = 100; frame < frames; frame++)
	{
		CHECK(floats[frame * 2] == doctest::Approx(12345.0 / 32768.0).epsilon(0.00002));
		CHECK(floats[frame * 2 + 1] == doctest::Approx(-20000.0 / 32768.0).epsilon(0.00002));
	}

	for (uint32_t i = 0; i < 1000; i++)
		resampler.Write(12345, -20000);
	std::vector<int16_t> integers(600 * 2);
	frames = resampler.Read(integers.data(), 600);
	REQUIRE(frames == 600);
	for (size_t frame = 0; frame < frames; frame++)
	{
		CHECK(integers[frame * 2] == 12345);
		CHECK(integers[frame * 2 + 1] == -20000);
	}
}

TEST_CASE("AudioResampler overshoot on a full-scale square wave is bounded and int16 output saturates")
{
	AudioResampler resampler(c_MasterClock, c_YmDivider, 48000);
	for (uint32_t i = 0; i < 6000; i++)
	{
		int16_t sample = ((i / 150) & 1) ? int16_t(32767) : int16_t(-32768);
		resampler.Write(sample, sample);
	}

	std::vector<float> floats(2500 * 2);
	size_t frames = resampler.Read(floats.data(), 2500);
	REQUIRE(frames == 2500);
	float peak = 0.0f;
	for (size_t i = 0; i < frames * 2; i++)
		peak = std::max(peak, std::abs(floats[i]));
	// Band-limiting a step makes it ring (Gibbs). For this filter the worst case over all sub-sample
	// positions is 12 % of the step height, which for a rail-to-rail step is 1.24 of full scale.
	CHECK(peak > 1.02f);
	CHECK(peak < 1.25f);

	// The int16 path clamps the ringing instead of wrapping it: wherever the float output exceeds
	// full scale, the int16 output of an identically fed resampler sits on the rail of the same sign.
	AudioResampler floatSide(c_MasterClock, c_YmDivider, 48000);
	AudioResampler integerSide(c_MasterClock, c_YmDivider, 48000);
	for (uint32_t i = 0; i < 6000; i++)
	{
		int16_t sample = ((i / 150) & 1) ? int16_t(32767) : int16_t(-32768);
		floatSide.Write(sample, sample);
		integerSide.Write(sample, sample);
	}
	std::vector<int16_t> integers(2500 * 2);
	REQUIRE(floatSide.Read(floats.data(), 2500) == 2500);
	REQUIRE(integerSide.Read(integers.data(), 2500) == 2500);
	size_t clamped = 0;
	for (size_t i = 0; i < 2500 * 2; i++)
	{
		if (floats[i] >= 1.0f)
		{
			CHECK(integers[i] == 32767);
			clamped++;
		}
		else if (floats[i] <= -1.0f)
		{
			CHECK(integers[i] == -32768);
			clamped++;
		}
		else
		{
			CHECK(std::abs(integers[i] - floats[i] * 32768.0f) <= 1.0f);
		}
	}
	CHECK(clamped > 100);
}

TEST_CASE("AudioResampler rejects tones above the output Nyquist frequency by more than 40 dB")
{
	// PSG rate to 48 kHz: anything above 24 kHz would alias into the audible band.
	{
		AudioResampler reference(c_MasterClock, c_PsgDivider, 48000);
		double passLevel = Rms(Channel(ResampleSine(reference, c_PsgRate, 1000.0, 16384.0, 200000), 0, 200));
		for (double frequency : { 25000.0, 30000.0, 40000.0, 47000.0, 60000.0, 95000.0, 110000.0 })
		{
			CAPTURE(frequency);
			AudioResampler resampler(c_MasterClock, c_PsgDivider, 48000);
			double level = Rms(Channel(ResampleSine(resampler, c_PsgRate, frequency, 16384.0, 200000), 0, 200));
			CHECK(Decibels(level / passLevel) < -40.0);
		}
	}
	// YM2612 rate to 48 kHz: the band between 24 kHz and the chip's own Nyquist frequency (26.6 kHz).
	{
		AudioResampler reference(c_MasterClock, c_YmDivider, 48000);
		double passLevel = Rms(Channel(ResampleSine(reference, c_YmRate, 1000.0, 16384.0, 60000), 0, 200));
		for (double frequency : { 24500.0, 25500.0, 26500.0 })
		{
			CAPTURE(frequency);
			AudioResampler resampler(c_MasterClock, c_YmDivider, 48000);
			double level = Rms(Channel(ResampleSine(resampler, c_YmRate, frequency, 16384.0, 60000), 0, 200));
			CHECK(Decibels(level / passLevel) < -40.0);
		}
	}
}

TEST_CASE("AudioResampler converts upwards without imaging")
{
	// 22050 Hz to 48000 Hz: a 9 kHz tone has an image at 13.05 kHz that the filter must remove.
	AudioResampler resampler(22050, 1, 48000);
	std::vector<double> left = Channel(ResampleSine(resampler, 22050.0, 9000.0, 16384.0, 30000), 0, 200);
	CHECK(MeasureFrequency(left) * 48000.0 == doctest::Approx(9000.0).epsilon(0.0005));
	CHECK(Rms(left) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.01));

	double real = 0.0;
	double imaginary = 0.0;
	for (size_t i = 0; i < left.size(); i++)
	{
		double angle = 2.0 * c_Pi * 13050.0 * static_cast<double>(i) / 48000.0;
		real += left[i] * std::cos(angle);
		imaginary += left[i] * std::sin(angle);
	}
	double image = 2.0 * std::sqrt(real * real + imaginary * imaginary) / static_cast<double>(left.size());
	CHECK(Decibels(image / 0.5) < -60.0);
}

TEST_CASE("AudioResampler produces the exact number of output frames with no drift")
{
	// One output period is 53693175 / (1008 * 48000) input periods, a ratio with no short repeat.
	AudioResampler resampler(c_MasterClock, c_YmDivider, 48000);
	uint32_t taps = resampler.GetTapCount();
	CHECK(taps % 2 == 0);
	CHECK(taps >= AudioResampler::DefaultBaseTaps);

	// Count independently: output k exists once floor(k * N / D) + taps <= frames written.
	const uint64_t numerator = c_MasterClock;
	const uint64_t denominator = c_YmDivider * 48000;
	uint64_t expected = 0;
	float sink[512];
	const uint64_t totalInput = 53267 * 20 + 123;   // about 20 seconds
	for (uint64_t written = 1; written <= totalInput; written++)
	{
		resampler.Write(static_cast<int16_t>(written), 0);
		while ((expected * numerator) / denominator + taps <= written)
			expected++;
		if (written % 9973 == 0 || written < 200 || written == totalInput)
		{
			REQUIRE(resampler.GetOutputFrameCount() == expected);
			REQUIRE(resampler.GetOutputFrameCount(written) == expected);
		}
		if (resampler.GetAvailableFrameCount() >= 256)
			resampler.Read(sink, 256);
	}
	CHECK(resampler.GetInputFrameCount() == totalInput);
	CHECK(resampler.GetDroppedFrameCount() == 0);

	// And that count is the ideal one to within a frame: 48000 Hz for the duration, less the filter length.
	double ideal = static_cast<double>(totalInput - taps + 1) * 48000.0 / c_YmRate;
	CHECK(std::abs(static_cast<double>(expected) - ideal) < 1.0);
	// 20 seconds at 48 kHz, minus the start-up.
	CHECK(expected > 959900);
	CHECK(expected < 960200);
}

TEST_CASE("AudioResampler output frame count is exact for integer and upward ratios too")
{
	struct Case
	{
		uint64_t Numerator;
		uint64_t Denominator;
		uint32_t OutputRate;
	};
	for (const Case& testCase : { Case{ 96000, 1, 48000 }, Case{ 48000, 1, 48000 }, Case{ 22050, 1, 48000 }, Case{ c_MasterClock, c_PsgDivider, 44100 } })
	{
		AudioResampler resampler(testCase.Numerator, testCase.Denominator, testCase.OutputRate, 16);
		uint32_t taps = resampler.GetTapCount();
		uint64_t expected = 0;
		float sink[2048];
		for (uint64_t written = 1; written <= 20011; written++)
		{
			resampler.Write(0, 0);
			while ((expected * testCase.Numerator) / (testCase.Denominator * testCase.OutputRate) + taps <= written)
				expected++;
			REQUIRE(resampler.GetOutputFrameCount() == expected);
			REQUIRE(resampler.GetOutputFrameCount(written) == expected);
			resampler.Read(sink, 1024);
		}
	}
}

TEST_CASE("AudioResampler delays the signal by its reported latency")
{
	AudioResampler resampler(48000, 1, 48000);
	// Same rate in and out: an impulse comes out as a single sample, delayed.
	for (uint32_t i = 0; i < 400; i++)
		resampler.Write(i == 100 ? int16_t(16384) : int16_t(0), 0);
	std::vector<float> output(400 * 2);
	size_t frames = resampler.Read(output.data(), 400);
	size_t peakIndex = 0;
	for (size_t frame = 0; frame < frames; frame++)
	{
		if (std::abs(output[frame * 2]) > std::abs(output[peakIndex * 2]))
			peakIndex = frame;
	}
	// Output frame k is centred on input frame k + latency.
	CHECK(static_cast<double>(peakIndex) + resampler.GetLatency() == 100.0);
	CHECK(output[peakIndex * 2] > 0.4f);
}

TEST_CASE("AudioResampler is deterministic and Reset() returns it to its initial state")
{
	AudioResampler first(c_MasterClock, c_YmDivider, 48000);
	AudioResampler second(c_MasterClock, c_YmDivider, 48000);
	std::vector<float> firstOutput = ResampleSine(first, c_YmRate, 3210.0, 20000.0, 20000);
	std::vector<float> secondOutput = ResampleSine(second, c_YmRate, 3210.0, 20000.0, 20000);
	REQUIRE(firstOutput.size() == secondOutput.size());
	CHECK(std::equal(firstOutput.begin(), firstOutput.end(), secondOutput.begin()));

	first.Reset();
	CHECK(first.GetInputFrameCount() == 0);
	CHECK(first.GetOutputFrameCount() == 0);
	CHECK(first.GetAvailableFrameCount() == 0);
	std::vector<float> again = ResampleSine(first, c_YmRate, 3210.0, 20000.0, 20000);
	REQUIRE(again.size() == firstOutput.size());
	CHECK(std::equal(firstOutput.begin(), firstOutput.end(), again.begin()));
}

TEST_CASE("AudioResampler drops the oldest frames when its output queue overflows")
{
	AudioResampler resampler(48000, 1, 48000, 16, 64);
	uint32_t taps = resampler.GetTapCount();
	// A ramp, so each output frame identifies the input frame it came from.
	for (uint32_t i = 0; i < taps + 200; i++)
		resampler.Write(static_cast<int16_t>(i * 10), 0);

	CHECK(resampler.GetOutputFrameCount() == 201);
	CHECK(resampler.GetAvailableFrameCount() == 64);
	CHECK(resampler.GetDroppedFrameCount() == 201 - 64);

	std::vector<int16_t> output(100 * 2);
	size_t frames = resampler.Read(output.data(), 100);
	REQUIRE(frames == 64);
	CHECK(resampler.GetAvailableFrameCount() == 0);
	// The newest 64 frames survived, in order.
	for (size_t frame = 1; frame < frames; frame++)
		CHECK(output[frame * 2] - output[(frame - 1) * 2] == 10);
	uint32_t lastInput = taps + 199;
	CHECK(output[63 * 2] == doctest::Approx((lastInput - (taps - 1) + resampler.GetLatency()) * 10.0).epsilon(0.001));
}
