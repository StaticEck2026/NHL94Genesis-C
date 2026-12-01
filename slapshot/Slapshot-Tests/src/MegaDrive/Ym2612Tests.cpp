#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Ym2612.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {

	constexpr double c_Pi = 3.14159265358979323846;
	// Register offsets of operators S1..S4 (the chip's slot order is S1, S3, S2, S4).
	constexpr std::array<uint8_t, 4> c_OperatorOffset = { 0, 8, 4, 12 };

	void WriteRegister(Ym2612& ym, uint8_t part, uint8_t address, uint8_t value)
	{
		ym.Write(static_cast<uint8_t>(part * 2), address);
		ym.Write(static_cast<uint8_t>(part * 2 + 1), value);
	}

	void WriteOperator(Ym2612& ym, uint32_t channel, uint32_t op, uint8_t base, uint8_t value)
	{
		WriteRegister(ym, static_cast<uint8_t>(channel / 3), static_cast<uint8_t>(base + c_OperatorOffset[op] + channel % 3), value);
	}

	void SetFrequency(Ym2612& ym, uint32_t channel, uint16_t fnumber, uint8_t block)
	{
		uint8_t part = static_cast<uint8_t>(channel / 3);
		WriteRegister(ym, part, static_cast<uint8_t>(0xA4 + channel % 3), static_cast<uint8_t>((block << 3) | (fnumber >> 8)));
		WriteRegister(ym, part, static_cast<uint8_t>(0xA0 + channel % 3), static_cast<uint8_t>(fnumber & 0xFF));
	}

	void SetKeys(Ym2612& ym, uint32_t channel, uint8_t operatorMask)
	{
		WriteRegister(ym, 0, 0x28, static_cast<uint8_t>((operatorMask << 4) | (channel % 3) | (channel >= 3 ? 4 : 0)));
	}

	// All four operators: multiple 1, silent (TL 127), instant attack, no decay, fastest release.
	// Algorithm 7 makes every operator a carrier, so raising one TL gives a plain sine.
	void SetupVoice(Ym2612& ym, uint32_t channel, uint8_t algorithm = 7, uint8_t feedback = 0)
	{
		for (uint32_t op = 0; op < 4; op++)
		{
			WriteOperator(ym, channel, op, 0x30, 0x01);
			WriteOperator(ym, channel, op, 0x40, 127);
			WriteOperator(ym, channel, op, 0x50, 31);
			WriteOperator(ym, channel, op, 0x60, 0);
			WriteOperator(ym, channel, op, 0x70, 0);
			WriteOperator(ym, channel, op, 0x80, 0x0F);
			WriteOperator(ym, channel, op, 0x90, 0);
		}
		uint8_t part = static_cast<uint8_t>(channel / 3);
		WriteRegister(ym, part, static_cast<uint8_t>(0xB0 + channel % 3), static_cast<uint8_t>((feedback << 3) | algorithm));
		WriteRegister(ym, part, static_cast<uint8_t>(0xB4 + channel % 3), 0xC0);
	}

	// A chip with the ladder effect off (so silence is exactly zero) playing a full-volume sine from
	// S1 of channel 1 with a period of exactly 64 samples (F-number 1024, block 5).
	void SetupSine(Ym2612& ym, uint32_t channel = 0)
	{
		ym.SetLadderEffectEnabled(false);
		SetupVoice(ym, channel);
		WriteOperator(ym, channel, 0, 0x40, 0);
		SetFrequency(ym, channel, 1024, 5);
	}

	struct Stereo
	{
		std::vector<double> Left;
		std::vector<double> Right;
	};

	// Output in DAC steps (the int16 output divided by the chip's output scale).
	Stereo RenderStereo(Ym2612& ym, size_t count)
	{
		Stereo result;
		result.Left.reserve(count);
		result.Right.reserve(count);
		for (size_t i = 0; i < count; i++)
		{
			int16_t left = 0;
			int16_t right = 0;
			ym.Clock(left, right);
			result.Left.push_back(static_cast<double>(left) / Ym2612::OutputScale);
			result.Right.push_back(static_cast<double>(right) / Ym2612::OutputScale);
		}
		return result;
	}

	std::vector<double> Render(Ym2612& ym, size_t count)
	{
		return RenderStereo(ym, count).Left;
	}

	double Peak(const std::vector<double>& samples, size_t begin = 0, size_t end = SIZE_MAX)
	{
		double peak = 0.0;
		for (size_t i = begin; i < std::min(end, samples.size()); i++)
			peak = std::max(peak, std::abs(samples[i]));
		return peak;
	}

	// RMS of the AC part of the signal.
	double Rms(const std::vector<double>& samples)
	{
		double mean = 0.0;
		for (double sample : samples)
			mean += sample;
		mean /= static_cast<double>(samples.size());
		double sum = 0.0;
		for (double sample : samples)
			sum += (sample - mean) * (sample - mean);
		return std::sqrt(sum / static_cast<double>(samples.size()));
	}

	// Amplitude of the component at `frequency` (cycles per sample) by a single-bin DFT.
	double Amplitude(const std::vector<double>& samples, double frequency)
	{
		double real = 0.0;
		double imaginary = 0.0;
		for (size_t i = 0; i < samples.size(); i++)
		{
			double angle = 2.0 * c_Pi * frequency * static_cast<double>(i);
			real += samples[i] * std::cos(angle);
			imaginary -= samples[i] * std::sin(angle);
		}
		return 2.0 * std::sqrt(real * real + imaginary * imaginary) / static_cast<double>(samples.size());
	}

	// Frequency in cycles per sample from the first and last interpolated upward crossings.
	// The 9-bit truncation biases the output by half a step, hence the 0.5.
	double MeasureFrequency(const std::vector<double>& samples, size_t begin = 0, size_t end = SIZE_MAX)
	{
		end = std::min(end, samples.size());
		double first = -1.0;
		double last = -1.0;
		size_t crossings = 0;
		for (size_t i = begin + 1; i < end; i++)
		{
			double a = samples[i - 1] + 0.5;
			double b = samples[i] + 0.5;
			if (a < 0.0 && b >= 0.0)
			{
				double time = static_cast<double>(i - 1) + a / (a - b);
				if (crossings == 0)
					first = time;
				last = time;
				crossings++;
			}
		}
		if (crossings < 2)
			return 0.0;
		return static_cast<double>(crossings - 1) / (last - first);
	}

	double Decibels(double ratio)
	{
		return 20.0 * std::log10(ratio);
	}

	bool AllZero(const std::vector<double>& samples, size_t begin, size_t end)
	{
		for (size_t i = begin; i < std::min(end, samples.size()); i++)
		{
			if (samples[i] != 0.0)
				return false;
		}
		return true;
	}

	// Number of Clock() calls until the given status bit is set, or 0 if it is not within the limit.
	uint32_t ClocksUntilStatus(Ym2612& ym, uint8_t mask, uint32_t limit)
	{
		int16_t left = 0;
		int16_t right = 0;
		for (uint32_t i = 1; i <= limit; i++)
		{
			ym.Clock(left, right);
			if (ym.ReadStatus() & mask)
				return i;
		}
		return 0;
	}

	// Peak level of consecutive 64-sample windows (one carrier period of the SetupSine voice).
	std::vector<double> WindowPeaks(const std::vector<double>& samples)
	{
		std::vector<double> peaks;
		for (size_t begin = 0; begin + 64 <= samples.size(); begin += 64)
			peaks.push_back(Peak(samples, begin, begin + 64));
		return peaks;
	}

}

TEST_CASE("YM2612 is silent and idle after reset")
{
	Ym2612 ym;
	CHECK(ym.ReadStatus() == 0);
	CHECK_FALSE(ym.IsInterruptAsserted());

	// With the ladder effect the silent chip sits at its DC offset: six channels, four steps each.
	Stereo withLadder = RenderStereo(ym, 100);
	for (size_t i = 0; i < 100; i++)
	{
		CHECK(withLadder.Left[i] == 24.0);
		CHECK(withLadder.Right[i] == 24.0);
	}

	ym.SetLadderEffectEnabled(false);
	Stereo plain = RenderStereo(ym, 100);
	CHECK(AllZero(plain.Left, 0, 100));
	CHECK(AllZero(plain.Right, 0, 100));
}

TEST_CASE("YM2612 address writes select the register and the part for the next data write")
{
	Ym2612 ym;
	WriteRegister(ym, 0, 0xB0, 0x3A);
	WriteRegister(ym, 1, 0xB1, 0x15);
	CHECK(ym.GetRegister(0, 0xB0) == 0x3A);
	CHECK(ym.GetRegister(1, 0xB1) == 0x15);
	CHECK(ym.GetRegister(1, 0xB0) == 0x00);
	CHECK(ym.GetChannelInfo(0).Algorithm == 2);
	CHECK(ym.GetChannelInfo(0).Feedback == 7);
	CHECK(ym.GetChannelInfo(4).Algorithm == 5);
	CHECK(ym.GetChannelInfo(4).Feedback == 2);

	// The address stays latched: a second data write goes to the same register.
	ym.Write(1, 0x07);
	CHECK(ym.GetRegister(0, 0xB0) == 0x3A);
	CHECK(ym.GetRegister(1, 0xB1) == 0x07);
	CHECK(ym.GetChannelInfo(4).Algorithm == 7);

	// The part comes from the address write, not from which data port is used.
	ym.Write(2, 0xB2);
	ym.Write(1, 0x04);
	CHECK(ym.GetRegister(1, 0xB2) == 0x04);
	CHECK(ym.GetRegister(0, 0xB2) == 0x00);
	CHECK(ym.GetChannelInfo(5).Algorithm == 4);
	CHECK(ym.GetChannelInfo(2).Algorithm == 0);
}

TEST_CASE("YM2612 ignores global registers addressed through part II and the unused fourth channel slot")
{
	Ym2612 ym;
	WriteRegister(ym, 1, 0x2B, 0x80);
	CHECK(ym.GetRegister(0, 0x2B) == 0x00);
	CHECK_FALSE(ym.GetState().DacEnabled);
	WriteRegister(ym, 1, 0x28, 0xF0);
	CHECK(ym.GetChannelInfo(0).KeyOnMask == 0);

	WriteRegister(ym, 0, 0xB3, 0x07);
	for (uint32_t channel = 0; channel < Ym2612::ChannelCount; channel++)
		CHECK(ym.GetChannelInfo(channel).Algorithm == 0);
}

TEST_CASE("YM2612 frequency high byte is latched until the low byte is written")
{
	Ym2612 ym;
	SetFrequency(ym, 1, 0x123, 3);
	CHECK(ym.GetChannelInfo(1).FNumber == 0x123);
	CHECK(ym.GetChannelInfo(1).Block == 3);

	// A new high byte alone changes nothing.
	WriteRegister(ym, 0, 0xA5, static_cast<uint8_t>((6 << 3) | 0x05));
	CHECK(ym.GetChannelInfo(1).FNumber == 0x123);
	CHECK(ym.GetChannelInfo(1).Block == 3);

	// The low byte commits both.
	WriteRegister(ym, 0, 0xA1, 0x77);
	CHECK(ym.GetChannelInfo(1).FNumber == 0x577);
	CHECK(ym.GetChannelInfo(1).Block == 6);

	// A low byte without a new high byte reuses the latch.
	WriteRegister(ym, 0, 0xA1, 0x01);
	CHECK(ym.GetChannelInfo(1).FNumber == 0x501);
	CHECK(ym.GetChannelInfo(1).Block == 6);

	// Part II channels work the same way.
	SetFrequency(ym, 5, 0x7FF, 7);
	CHECK(ym.GetChannelInfo(5).FNumber == 0x7FF);
	CHECK(ym.GetChannelInfo(5).Block == 7);
	CHECK(ym.GetChannelInfo(2).FNumber == 0);
}

TEST_CASE("YM2612 register 0x28 keys individual operators of the selected channel")
{
	Ym2612 ym;
	SetKeys(ym, 0, 0x5);
	CHECK(ym.GetChannelInfo(0).KeyOnMask == 0x5);
	SetKeys(ym, 4, 0xA);
	CHECK(ym.GetChannelInfo(4).KeyOnMask == 0xA);
	CHECK(ym.GetChannelInfo(1).KeyOnMask == 0x0);
	SetKeys(ym, 5, 0xF);
	CHECK(ym.GetChannelInfo(5).KeyOnMask == 0xF);

	// Channel codes 3 and 7 do not exist.
	WriteRegister(ym, 0, 0x28, 0xF3);
	WriteRegister(ym, 0, 0x28, 0xF7);
	CHECK(ym.GetChannelInfo(0).KeyOnMask == 0x5);
	CHECK(ym.GetChannelInfo(2).KeyOnMask == 0x0);
	CHECK(ym.GetChannelInfo(3).KeyOnMask == 0x0);

	SetKeys(ym, 0, 0x4);
	CHECK(ym.GetChannelInfo(0).KeyOnMask == 0x4);
	SetKeys(ym, 0, 0x0);
	CHECK(ym.GetChannelInfo(0).KeyOnMask == 0x0);
}

TEST_CASE("YM2612 keying one operator in algorithm 7 sounds exactly that operator")
{
	// Each operator gets its own pitch through the multiple, so the spectrum tells which one plays.
	for (uint32_t keyed = 0; keyed < 4; keyed++)
	{
		Ym2612 ym;
		ym.SetLadderEffectEnabled(false);
		SetupVoice(ym, 0);
		SetFrequency(ym, 0, 1024, 3);   // period 256 samples at multiple 1
		for (uint32_t op = 0; op < 4; op++)
		{
			WriteOperator(ym, 0, op, 0x30, static_cast<uint8_t>(1u << op));   // multiples 1, 2, 4, 8
			WriteOperator(ym, 0, op, 0x40, 16);
		}
		SetKeys(ym, 0, static_cast<uint8_t>(1u << keyed));
		std::vector<double> samples = Render(ym, 2048);
		for (uint32_t op = 0; op < 4; op++)
		{
			double amplitude = Amplitude(samples, static_cast<double>(1u << op) / 256.0);
			if (op == keyed)
				CHECK(amplitude > 55.0);
			else
				CHECK(amplitude < 2.0);
		}
	}
}

TEST_CASE("YM2612 timer A overflows after exactly 1024 - N samples")
{
	for (uint16_t period : { 0, 1, 512, 1000, 1022, 1023 })
	{
		Ym2612 ym;
		WriteRegister(ym, 0, 0x24, static_cast<uint8_t>(period >> 2));
		WriteRegister(ym, 0, 0x25, static_cast<uint8_t>(period & 3));
		WriteRegister(ym, 0, 0x27, 0x05);   // load A, enable A flag
		CHECK(ym.ReadStatus() == 0x80);     // only busy from the write

		uint32_t expected = 1024u - period;
		CHECK(ClocksUntilStatus(ym, 0x01, 2000) == expected);
		CHECK(ym.IsInterruptAsserted());
		CHECK((ym.ReadStatus() & 0x02) == 0);

		// The flag stays until reset; the timer reloads itself and keeps its period.
		WriteRegister(ym, 0, 0x27, 0x15);
		CHECK((ym.ReadStatus() & 0x01) == 0);
		CHECK_FALSE(ym.IsInterruptAsserted());
		CHECK(ClocksUntilStatus(ym, 0x01, 2000) == expected);
	}
}

TEST_CASE("YM2612 timer B overflows after exactly 16 * (256 - N) samples")
{
	for (uint16_t period : { 0, 100, 200, 254, 255 })
	{
		Ym2612 ym;
		WriteRegister(ym, 0, 0x26, static_cast<uint8_t>(period));
		WriteRegister(ym, 0, 0x27, 0x0A);   // load B, enable B flag

		uint32_t expected = 16u * (256u - period);
		CHECK(ClocksUntilStatus(ym, 0x02, 5000) == expected);
		CHECK(ym.IsInterruptAsserted());
		CHECK((ym.ReadStatus() & 0x01) == 0);

		WriteRegister(ym, 0, 0x27, 0x2A);
		CHECK((ym.ReadStatus() & 0x02) == 0);
		CHECK(ClocksUntilStatus(ym, 0x02, 5000) == expected);
	}
}

TEST_CASE("YM2612 timer flags need their enable bits and timers need their load bits")
{
	Ym2612 ym;
	WriteRegister(ym, 0, 0x24, 0xFF);   // timer A period 1020: 4 samples
	WriteRegister(ym, 0, 0x26, 0xFF);   // timer B period 255: 16 samples

	// Loaded but flags not enabled: nothing is reported.
	WriteRegister(ym, 0, 0x27, 0x03);
	CHECK(ClocksUntilStatus(ym, 0x03, 200) == 0);
	CHECK_FALSE(ym.IsInterruptAsserted());

	// Flags enabled but timers stopped: nothing happens.
	WriteRegister(ym, 0, 0x27, 0x0C);
	CHECK(ClocksUntilStatus(ym, 0x03, 200) == 0);

	// Both running with flags enabled: A after 4 samples, B at the next multiple of 16 samples.
	WriteRegister(ym, 0, 0x27, 0x0F);
	CHECK(ClocksUntilStatus(ym, 0x01, 200) == 4);
	CHECK(ClocksUntilStatus(ym, 0x02, 200) != 0);
	CHECK((ym.ReadStatus() & 0x03) == 0x03);

	// The reset bits clear one flag each and are not sticky.
	WriteRegister(ym, 0, 0x27, 0x10);
	CHECK((ym.ReadStatus() & 0x03) == 0x02);
	CHECK(ym.IsInterruptAsserted());
	WriteRegister(ym, 0, 0x27, 0x20);
	CHECK((ym.ReadStatus() & 0x03) == 0x00);
	CHECK_FALSE(ym.IsInterruptAsserted());
}

TEST_CASE("YM2612 timer A period uses all ten bits from registers 0x24 and 0x25")
{
	Ym2612 ym;
	WriteRegister(ym, 0, 0x24, 0xFF);
	WriteRegister(ym, 0, 0x25, 0x02);   // N = 1022: 2 samples
	WriteRegister(ym, 0, 0x27, 0x05);
	CHECK(ClocksUntilStatus(ym, 0x01, 100) == 2);
}

TEST_CASE("YM2612 busy flag is set by a data write for a fixed number of samples")
{
	Ym2612 ym;
	ym.Write(0, 0x30);
	CHECK((ym.ReadStatus() & 0x80) == 0);   // address writes do not raise busy
	ym.Write(1, 0x01);
	CHECK((ym.ReadStatus() & 0x80) != 0);

	int16_t left = 0;
	int16_t right = 0;
	for (uint32_t i = 0; i < Ym2612::BusySamples; i++)
	{
		CHECK((ym.ReadStatus() & 0x80) != 0);
		ym.Clock(left, right);
	}
	CHECK((ym.ReadStatus() & 0x80) == 0);
}

TEST_CASE("YM2612 carrier frequency follows fnum * 2^(block-1) * multiple / 2^20 of the sample rate")
{
	struct Case
	{
		uint16_t FNumber;
		uint8_t Block;
		uint8_t Multiple;
	};
	const std::array<Case, 8> cases =
	{{
		{ 1024, 5, 1 }, { 653, 4, 1 }, { 300, 2, 1 }, { 1100, 3, 2 },
		{ 2047, 7, 1 }, { 700, 4, 0 }, { 500, 1, 3 }, { 1211, 2, 15 }
	}};

	for (const Case& testCase : cases)
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x30, testCase.Multiple);
		SetFrequency(ym, 0, testCase.FNumber, testCase.Block);
		SetKeys(ym, 0, 0x1);
		std::vector<double> samples = Render(ym, 60000);

		double multiple = testCase.Multiple == 0 ? 0.5 : testCase.Multiple;
		double expected = testCase.FNumber * std::pow(2.0, testCase.Block - 1) * multiple / 1048576.0;
		CAPTURE(testCase.FNumber);
		CAPTURE(testCase.Block);
		CAPTURE(testCase.Multiple);
		CHECK(MeasureFrequency(samples) == doctest::Approx(expected).epsilon(0.0002));
		CHECK(ym.GetChannelInfo(0).FrequencyRatio[0] == doctest::Approx(expected).epsilon(0.000001));
		// It is a sine that uses the full 9-bit range (the negative peak truncates to -256).
		CHECK(*std::max_element(samples.begin(), samples.end()) == 255.0);
		CHECK(*std::min_element(samples.begin(), samples.end()) == -256.0);
		CHECK(Rms(samples) == doctest::Approx(255.0 / std::sqrt(2.0)).epsilon(0.01));
	}
}

TEST_CASE("YM2612 total level attenuates by 0.75 dB per step and 127 is silence")
{
	auto render = [](uint8_t totalLevel)
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x40, totalLevel);
		SetKeys(ym, 0, 0x1);
		return Render(ym, 6400);
	};

	double reference = Rms(render(0));
	for (uint8_t totalLevel : { 1, 2, 3, 4, 8, 12, 16, 24, 32 })
	{
		CAPTURE(totalLevel);
		double attenuation = -Decibels(Rms(render(totalLevel)) / reference);
		CHECK(attenuation == doctest::Approx(0.7526 * totalLevel).epsilon(0.0).scale(1.0).epsilon(0.15 / (0.7526 * totalLevel)));
	}

	std::vector<double> silent = render(127);
	CHECK(AllZero(silent, 0, silent.size()));
}

TEST_CASE("YM2612 key off releases to silence in the time the release rate predicts")
{
	// F-number 1024 block 5 has key code 22; with key scale 0 that adds 2 to the rate.
	// RR 15: rate 63, 8 steps per envelope tick (3 samples). Full silence needs attenuation 832.
	{
		Ym2612 ym;
		SetupSine(ym);
		SetKeys(ym, 0, 0x1);
		Render(ym, 640);
		SetKeys(ym, 0, 0x0);
		std::vector<double> samples = Render(ym, 2000);
		CHECK(Peak(samples, 0, 32) > 100.0);
		CHECK_FALSE(AllZero(samples, 200, 300));
		CHECK(AllZero(samples, 104 * 3 + 6, samples.size()));
	}
	// RR 8: rate 36, one half-step every 4 ticks: 1664 updates of 12 samples each.
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x80, 0x08);
		SetKeys(ym, 0, 0x1);
		Render(ym, 640);
		SetKeys(ym, 0, 0x0);
		std::vector<double> samples = Render(ym, 24000);
		CHECK(Peak(samples, 0, 64) > 200.0);
		CHECK_FALSE(AllZero(samples, 19000, 19900));
		CHECK(AllZero(samples, 1664 * 12 + 24, samples.size()));
		// Halfway there (attenuation 416, 39 dB) the peak has dropped to about 255 / 90.
		CHECK(Peak(samples, 9984, 10048) == doctest::Approx(2.0).epsilon(0.6));
	}
	// RR 0 still releases (the rate is 2 * RR + 1), just very slowly.
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x80, 0x00);
		SetKeys(ym, 0, 0x1);
		Render(ym, 640);
		SetKeys(ym, 0, 0x0);
		std::vector<double> samples = Render(ym, 60000);
		CHECK(Peak(samples, 0, 64) > 200.0);
		CHECK(Peak(samples, 59000, 60000) < Peak(samples, 0, 64));
		CHECK(Peak(samples, 59000, 60000) > 20.0);
		CHECK(ym.GetChannelInfo(0).Phase[0] == Ym2612::EnvelopePhase::Release);
	}
}

TEST_CASE("YM2612 higher attack rates reach full level sooner and the fastest is instant")
{
	auto samplesUntilLoud = [](uint8_t attackRate) -> size_t
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x50, attackRate);
		SetKeys(ym, 0, 0x1);
		std::vector<double> samples = Render(ym, 120000);
		for (size_t i = 0; i < samples.size(); i++)
		{
			if (std::abs(samples[i]) >= 200.0)
				return i;
		}
		return SIZE_MAX;
	};

	size_t previous = samplesUntilLoud(8);
	CHECK(previous != SIZE_MAX);
	for (uint8_t attackRate : { 12, 16, 20, 24, 28 })
	{
		CAPTURE(attackRate);
		size_t current = samplesUntilLoud(attackRate);
		CHECK(current < previous);
		previous = current;
	}
	// AR 31 has no attack curve: the first quarter period already reaches the peak.
	CHECK(samplesUntilLoud(31) <= 16);
	CHECK(samplesUntilLoud(31) < previous);

	// AR 0 never attacks.
	CHECK(samplesUntilLoud(0) == SIZE_MAX);
}

TEST_CASE("YM2612 attack is exponential: fast at first, slowing towards full level")
{
	Ym2612 ym;
	SetupSine(ym);
	WriteOperator(ym, 0, 0, 0x50, 12);
	SetKeys(ym, 0, 0x1);

	std::vector<uint16_t> attenuation;
	for (uint32_t i = 0; i < 200; i++)
	{
		Render(ym, 64);
		attenuation.push_back(ym.GetChannelInfo(0).Attenuation[0]);
	}
	// Monotonic, and the drop over the first stretch is larger than over the same stretch later.
	for (size_t i = 1; i < attenuation.size(); i++)
		CHECK(attenuation[i] <= attenuation[i - 1]);
	CHECK(attenuation[4] < Ym2612::MaxAttenuation);
	CHECK((attenuation[0] - attenuation[20]) > 2 * (attenuation[20] - attenuation[40]));
	CHECK(attenuation.back() == 0);
	CHECK(ym.GetChannelInfo(0).Phase[0] != Ym2612::EnvelopePhase::Attack);
}

TEST_CASE("YM2612 decay stops at the sustain level and holds there when the sustain rate is zero")
{
	for (uint8_t sustainLevel : { 2, 4, 8 })
	{
		CAPTURE(sustainLevel);
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x60, 20);
		WriteOperator(ym, 0, 0, 0x70, 0);
		WriteOperator(ym, 0, 0, 0x80, static_cast<uint8_t>((sustainLevel << 4) | 0x0F));
		SetKeys(ym, 0, 0x1);
		std::vector<double> samples = Render(ym, 40000);

		// 3 dB per sustain level step.
		double expected = 255.0 * std::pow(10.0, -3.0103 * sustainLevel / 20.0);
		CHECK(Peak(samples, 0, 64) > 240.0);
		CHECK(Peak(samples, 20000, 20640) == doctest::Approx(expected).epsilon(0.05));
		CHECK(Peak(samples, 39000, 39640) == Peak(samples, 20000, 20640));
		CHECK(ym.GetChannelInfo(0).Attenuation[0] == sustainLevel * 32);
		CHECK(ym.GetChannelInfo(0).Phase[0] == Ym2612::EnvelopePhase::Sustain);
	}
}

TEST_CASE("YM2612 sustain rate keeps decaying below the sustain level")
{
	Ym2612 ym;
	SetupSine(ym);
	WriteOperator(ym, 0, 0, 0x60, 31);
	WriteOperator(ym, 0, 0, 0x70, 16);
	WriteOperator(ym, 0, 0, 0x80, 0x2F);
	SetKeys(ym, 0, 0x1);
	std::vector<double> samples = Render(ym, 40000);
	CHECK(Peak(samples, 1000, 1064) < 190.0);
	CHECK(Peak(samples, 1000, 1064) > Peak(samples, 5000, 5064));
	CHECK(Peak(samples, 5000, 5064) > Peak(samples, 10000, 10064));
	CHECK(AllZero(samples, 39000, 40000));
}

TEST_CASE("YM2612 key scaling speeds up envelopes for higher notes")
{
	auto samplesUntilSilent = [](uint8_t keyScale, uint8_t block) -> size_t
	{
		Ym2612 ym;
		SetupSine(ym);
		SetFrequency(ym, 0, 1024, block);
		WriteOperator(ym, 0, 0, 0x50, static_cast<uint8_t>((keyScale << 6) | 31));
		WriteOperator(ym, 0, 0, 0x80, 0x06);
		SetKeys(ym, 0, 0x1);
		Render(ym, 640);
		SetKeys(ym, 0, 0x0);
		for (size_t i = 0; i < 200000; i += 64)
		{
			Render(ym, 64);
			if (ym.GetChannelInfo(0).Attenuation[0] == Ym2612::MaxAttenuation)
				return i;
		}
		return SIZE_MAX;
	};

	// At the top of the range each key scale setting is faster than the one before.
	size_t ks0 = samplesUntilSilent(0, 7);
	size_t ks1 = samplesUntilSilent(1, 7);
	size_t ks2 = samplesUntilSilent(2, 7);
	size_t ks3 = samplesUntilSilent(3, 7);
	CHECK(ks0 != SIZE_MAX);
	CHECK(ks1 < ks0);
	CHECK(ks2 < ks1);
	CHECK(ks3 < ks2);
	// With full key scaling a high note releases faster than a low one.
	CHECK(samplesUntilSilent(3, 7) < samplesUntilSilent(3, 1));
}

TEST_CASE("YM2612 algorithm 7 sums four identical carriers to four times one carrier")
{
	auto render = [](uint8_t operatorMask, uint8_t totalLevel)
	{
		Ym2612 ym;
		SetupSine(ym);
		for (uint32_t op = 0; op < 4; op++)
			WriteOperator(ym, 0, op, 0x40, totalLevel);
		SetKeys(ym, 0, operatorMask);
		return Render(ym, 6400);
	};

	// TL 16 is exactly a quarter of full scale, so four carriers just fit the channel's range.
	double one = Rms(render(0x1, 16));
	double four = Rms(render(0xF, 16));
	CHECK(four / one == doctest::Approx(4.0).epsilon(0.03));

	// At full level the channel accumulator saturates instead of wrapping.
	std::vector<double> saturated = render(0xF, 0);
	CHECK(*std::max_element(saturated.begin(), saturated.end()) == 255.0);
	CHECK(*std::min_element(saturated.begin(), saturated.end()) == -256.0);
}

TEST_CASE("YM2612 algorithms route the documented number of operators to the output")
{
	// With modulation silenced nothing distinguishes the algorithms except how many carriers they sum,
	// so only carriers are given a level: an operator that is a modulator in the algorithm under test
	// would otherwise change the timbre rather than the level.
	const std::array<uint8_t, 8> carrierMasks = { 0x8, 0x8, 0x8, 0x8, 0xA, 0xE, 0xE, 0xF };
	for (uint8_t algorithm = 0; algorithm < 8; algorithm++)
	{
		CAPTURE(algorithm);
		// Every operator audible on its own pitch: carriers show up as spectral lines of full size.
		Ym2612 ym;
		ym.SetLadderEffectEnabled(false);
		SetupVoice(ym, 0, algorithm);
		SetFrequency(ym, 0, 1024, 3);
		for (uint32_t op = 0; op < 4; op++)
		{
			WriteOperator(ym, 0, op, 0x30, static_cast<uint8_t>(1u << op));
			bool carrier = (carrierMasks[algorithm] >> op) & 1;
			WriteOperator(ym, 0, op, 0x40, carrier ? 16 : 127);
		}
		SetKeys(ym, 0, 0xF);
		std::vector<double> samples = Render(ym, 2048);
		for (uint32_t op = 0; op < 4; op++)
		{
			CAPTURE(op);
			double amplitude = Amplitude(samples, static_cast<double>(1u << op) / 256.0);
			if ((carrierMasks[algorithm] >> op) & 1)
				CHECK(amplitude == doctest::Approx(63.0).epsilon(0.05));
			else
				CHECK(amplitude < 1.0);
		}
	}
}

TEST_CASE("YM2612 algorithms connect each modulator to the documented operators")
{
	// Connections[algorithm][modulator] is the set of operators that modulator feeds directly.
	const uint8_t connections[8][4] =
	{
		{ 0x2, 0x4, 0x8, 0x0 },   // S1 > S2 > S3 > S4
		{ 0x4, 0x4, 0x8, 0x0 },   // (S1 + S2) > S3 > S4
		{ 0x8, 0x4, 0x8, 0x0 },   // (S1 + (S2 > S3)) > S4
		{ 0x2, 0x8, 0x8, 0x0 },   // ((S1 > S2) + S3) > S4
		{ 0x2, 0x0, 0x8, 0x0 },   // (S1 > S2) + (S3 > S4)
		{ 0xE, 0x0, 0x0, 0x0 },   // S1 > (S2, S3, S4)
		{ 0x2, 0x0, 0x0, 0x0 },   // (S1 > S2) + S3 + S4
		{ 0x0, 0x0, 0x0, 0x0 }
	};

	for (uint8_t algorithm = 0; algorithm < 8; algorithm++)
	{
		for (uint32_t modulator = 0; modulator < 4; modulator++)
		{
			for (uint32_t target = 0; target < 4; target++)
			{
				if (target == modulator)
					continue;
				CAPTURE(algorithm);
				CAPTURE(modulator);
				CAPTURE(target);

				// Only the modulator and the target make a signal; a modulated target is no longer a sine.
				Ym2612 ym;
				SetupVoice(ym, 0, algorithm);
				SetFrequency(ym, 0, 1024, 5);
				WriteOperator(ym, 0, modulator, 0x40, 24);
				WriteOperator(ym, 0, target, 0x40, 0);
				SetKeys(ym, 0, 0xF);
				Render(ym, 64);
				std::vector<double> targetOutput;
				for (uint32_t i = 0; i < 640; i++)
				{
					Render(ym, 1);
					targetOutput.push_back(ym.GetChannelInfo(0).OperatorOutput[target]);
				}

				double fundamental = Amplitude(targetOutput, 1.0 / 64.0);
				double harmonics = Amplitude(targetOutput, 2.0 / 64.0) + Amplitude(targetOutput, 3.0 / 64.0);
				bool connected = (connections[algorithm][modulator] >> target) & 1;
				if (connected)
					CHECK(harmonics > 0.1 * fundamental);
				else
					CHECK(harmonics < 0.001 * fundamental);
			}
		}
	}
}

TEST_CASE("YM2612 operator 1 feedback adds harmonics that grow with the feedback level")
{
	auto harmonics = [](uint8_t feedback)
	{
		Ym2612 ym;
		ym.SetLadderEffectEnabled(false);
		SetupVoice(ym, 0, 7, feedback);
		WriteOperator(ym, 0, 0, 0x40, 0);
		SetFrequency(ym, 0, 1024, 5);
		SetKeys(ym, 0, 0x1);
		Render(ym, 640);
		std::vector<double> samples = Render(ym, 6400);
		double sum = 0.0;
		for (uint32_t harmonic = 2; harmonic <= 8; harmonic++)
			sum += Amplitude(samples, harmonic / 64.0);
		return sum;
	};

	CHECK(harmonics(0) < 1.0);
	double previous = harmonics(0);
	for (uint8_t feedback = 1; feedback <= 4; feedback++)
	{
		CAPTURE(feedback);
		double current = harmonics(feedback);
		CHECK(current > previous);
		previous = current;
	}
	// Beyond that the spectrum is saturated with harmonics (the wave approaches a sawtooth and then noise).
	for (uint8_t feedback = 5; feedback <= 7; feedback++)
		CHECK(harmonics(feedback) > 100.0);

	// Feedback belongs to S1 only: the other operators stay pure with feedback at maximum.
	Ym2612 ym;
	ym.SetLadderEffectEnabled(false);
	SetupVoice(ym, 0, 7, 7);
	WriteOperator(ym, 0, 2, 0x40, 0);
	SetFrequency(ym, 0, 1024, 5);
	SetKeys(ym, 0, 0x4);
	std::vector<double> samples = Render(ym, 6400);
	CHECK(Amplitude(samples, 2.0 / 64.0) + Amplitude(samples, 3.0 / 64.0) < 1.0);
}

TEST_CASE("YM2612 detune shifts the phase increment by the table value in the direction of its sign")
{
	// F-number 1024 block 4: key code 18, detune table row { 0, 3, 6, 9 }, base increment 8192.
	const std::array<int32_t, 8> expectedOffset = { 0, 3, 6, 9, 0, -3, -6, -9 };
	for (uint8_t detune = 0; detune < 8; detune++)
	{
		CAPTURE(detune);
		Ym2612 ym;
		SetupSine(ym);
		SetFrequency(ym, 0, 1024, 4);
		WriteOperator(ym, 0, 0, 0x30, static_cast<uint8_t>((detune << 4) | 1));
		SetKeys(ym, 0, 0x1);
		std::vector<double> samples = Render(ym, 120000);

		double expected = (8192.0 + expectedOffset[detune]) / 1048576.0;
		// The steps are 3.7e-4 apart in relative terms; the measurement resolves a tenth of that.
		CHECK(MeasureFrequency(samples) == doctest::Approx(expected).epsilon(0.00003));
	}
}

TEST_CASE("YM2612 detune is applied before the multiple")
{
	Ym2612 ym;
	SetupSine(ym);
	SetFrequency(ym, 0, 1024, 4);
	WriteOperator(ym, 0, 0, 0x30, 0x34);   // detune +9, multiple 4
	CHECK(ym.GetChannelInfo(0).FrequencyRatio[0] == doctest::Approx((8192.0 + 9.0) * 4.0 / 1048576.0).epsilon(1e-9));
	WriteOperator(ym, 0, 0, 0x30, 0x70);   // detune -9, multiple 1/2
	CHECK(ym.GetChannelInfo(0).FrequencyRatio[0] == doctest::Approx(4091.0 / 1048576.0).epsilon(1e-9));   // (8192 - 9) / 2, truncated
}

TEST_CASE("YM2612 LFO vibrato deviates the pitch at the LFO frequency, deeper for higher sensitivity")
{
	// LFO frequency 0 advances one of its 128 steps every 108 samples: 13824 samples per cycle.
	// Measuring the pitch over eighths of that cycle shows the vibrato waveform.
	constexpr size_t c_Window = 13824 / 8;
	auto windowFrequencies = [&](uint8_t sensitivity, bool lfoEnabled)
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteRegister(ym, 0, 0xB4, static_cast<uint8_t>(0xC0 | sensitivity));
		WriteRegister(ym, 0, 0x22, lfoEnabled ? 0x08 : 0x00);
		SetKeys(ym, 0, 0x1);
		std::vector<double> samples = Render(ym, c_Window * 24);
		std::vector<double> frequencies;
		for (size_t window = 0; window < 24; window++)
			frequencies.push_back(MeasureFrequency(samples, window * c_Window, (window + 1) * c_Window) * 64.0);
		return frequencies;
	};

	auto deviation = [](const std::vector<double>& frequencies)
	{
		return (*std::max_element(frequencies.begin(), frequencies.end()) - *std::min_element(frequencies.begin(), frequencies.end())) / 2.0;
	};

	// No vibrato without sensitivity or without the LFO.
	CHECK(deviation(windowFrequencies(0, true)) < 0.001);
	CHECK(deviation(windowFrequencies(7, false)) < 0.001);

	// Sensitivity 7 is +-80 cents at the peak (4.7 %); averaged over an eighth of a cycle a little less.
	std::vector<double> deep = windowFrequencies(7, true);
	CHECK(deviation(deep) > 0.030);
	CHECK(deviation(deep) < 0.048);
	for (size_t window = 0; window + 8 < deep.size(); window++)
	{
		// Periodic with the LFO cycle, and the second half cycle mirrors the first.
		CHECK(deep[window] == doctest::Approx(deep[window + 8]).epsilon(0.002));
		if (window + 4 < deep.size())
			CHECK((deep[window] - 1.0) == doctest::Approx(-(deep[window + 4] - 1.0)).epsilon(0.0).scale(1.0).epsilon(0.003 / 0.03));
	}
	// The first half cycle is sharp, the second flat.
	CHECK(deep[1] > 1.02);
	CHECK(deep[5] < 0.98);

	// Depth grows with every sensitivity step.
	double previous = 0.0;
	for (uint8_t sensitivity = 1; sensitivity <= 7; sensitivity++)
	{
		CAPTURE(sensitivity);
		double current = deviation(windowFrequencies(sensitivity, true));
		CHECK(current > previous);
		previous = current;
	}
}

TEST_CASE("YM2612 LFO tremolo modulates the level at the configured LFO frequency and depth")
{
	// Per-cycle peak level of the carrier (64 samples per carrier cycle).
	auto cyclePeaks = [](uint8_t lfoFrequency, uint8_t sensitivity, bool amEnable, size_t cycles)
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteRegister(ym, 0, 0xB4, static_cast<uint8_t>(0xC0 | (sensitivity << 4)));
		WriteOperator(ym, 0, 0, 0x60, amEnable ? 0x80 : 0x00);
		WriteRegister(ym, 0, 0x22, static_cast<uint8_t>(0x08 | lfoFrequency));
		SetKeys(ym, 0, 0x1);
		return WindowPeaks(Render(ym, cycles * 64));
	};

	auto depth = [](const std::vector<double>& peaks)
	{
		return Decibels(*std::max_element(peaks.begin(), peaks.end()) / *std::min_element(peaks.begin(), peaks.end()));
	};

	// Depths for AM sensitivity 0..3: 0, 1.4, 5.9 and 11.8 dB.
	const std::array<double, 4> expectedDepth = { 0.0, 1.4, 5.9, 11.8 };
	for (uint8_t sensitivity = 0; sensitivity < 4; sensitivity++)
	{
		CAPTURE(sensitivity);
		CHECK(depth(cyclePeaks(0, sensitivity, true, 432)) == doctest::Approx(expectedDepth[sensitivity]).epsilon(0.0).scale(1.0).epsilon(0.35 / std::max(expectedDepth[sensitivity], 0.35)));
	}
	// The operator's AM enable bit gates it.
	CHECK(depth(cyclePeaks(0, 3, false, 432)) == 0.0);

	// The tremolo period is 128 LFO steps: 108, 77, 71, 67, 62, 44, 8 and 5 samples per step.
	const std::array<uint32_t, 8> samplesPerStep = { 108, 77, 71, 67, 62, 44, 8, 5 };
	for (uint8_t lfoFrequency = 0; lfoFrequency < 6; lfoFrequency++)
	{
		CAPTURE(lfoFrequency);
		// One LFO cycle is 128 * step samples = 2 * step carrier cycles, a whole number.
		size_t period = samplesPerStep[lfoFrequency] * 2;
		std::vector<double> peaks = cyclePeaks(lfoFrequency, 3, true, period * 4);
		double repeatError = 0.0;
		double halfPeriodDifference = 0.0;
		for (size_t i = 0; i + period < peaks.size(); i++)
		{
			repeatError = std::max(repeatError, std::abs(peaks[i] - peaks[i + period]));
			halfPeriodDifference = std::max(halfPeriodDifference, std::abs(peaks[i] - peaks[i + period / 2]));
		}
		CHECK(repeatError <= 12.0);
		CHECK(halfPeriodDifference > 150.0);
	}

	// The two fastest settings are too fast to resolve per carrier cycle; count level minima instead.
	for (uint8_t lfoFrequency = 6; lfoFrequency < 8; lfoFrequency++)
	{
		CAPTURE(lfoFrequency);
		Ym2612 ym;
		SetupSine(ym);
		SetFrequency(ym, 0, 1024, 7);   // with multiple 2: an 8-sample carrier period, so the level is tracked closely
		WriteOperator(ym, 0, 0, 0x30, 0x02);
		WriteRegister(ym, 0, 0xB4, 0xF0);
		WriteOperator(ym, 0, 0, 0x60, 0x80);
		WriteRegister(ym, 0, 0x22, static_cast<uint8_t>(0x08 | lfoFrequency));
		SetKeys(ym, 0, 0x1);
		size_t period = samplesPerStep[lfoFrequency] * 128;
		std::vector<double> samples = Render(ym, period * 6);
		double repeatError = 0.0;
		for (size_t i = 0; i + period < samples.size(); i++)
			repeatError = std::max(repeatError, std::abs(Peak(samples, i, i + 8) - Peak(samples, i + period, i + period + 8)));
		CHECK(repeatError <= 30.0);
		CHECK(std::abs(Peak(samples, 0, 8) - Peak(samples, period / 2, period / 2 + 8)) > 150.0);
	}
}

TEST_CASE("YM2612 panning bits silence the corresponding side")
{
	auto render = [](uint8_t pan, bool ladder)
	{
		Ym2612 ym;
		SetupSine(ym);
		ym.SetLadderEffectEnabled(ladder);
		WriteRegister(ym, 0, 0xB4, pan);
		SetKeys(ym, 0, 0x1);
		return RenderStereo(ym, 640);
	};

	Stereo both = render(0xC0, false);
	CHECK(Peak(both.Left) == 256.0);
	CHECK(both.Left == both.Right);

	Stereo leftOnly = render(0x80, false);
	CHECK(Peak(leftOnly.Left) == 256.0);
	CHECK(AllZero(leftOnly.Right, 0, 640));

	Stereo rightOnly = render(0x40, false);
	CHECK(AllZero(rightOnly.Left, 0, 640));
	CHECK(Peak(rightOnly.Right) == 256.0);

	Stereo neither = render(0x00, false);
	CHECK(AllZero(neither.Left, 0, 640));
	CHECK(AllZero(neither.Right, 0, 640));

	// With the ladder effect a panned-away channel still leaks its sign: +-4 steps around the
	// offset of the five idle channels (5 * 4 steps).
	Stereo ladder = render(0x80, true);
	CHECK(Peak(ladder.Left) > 255.0);
	bool sawPositive = false;
	bool sawNegative = false;
	for (double sample : ladder.Right)
	{
		CHECK((sample == 24.0 || sample == 16.0));
		sawPositive |= sample == 24.0;
		sawNegative |= sample == 16.0;
	}
	CHECK(sawPositive);
	CHECK(sawNegative);
}

TEST_CASE("YM2612 ladder effect opens a gap between negative and non-negative samples")
{
	// DAC values around the midpoint give channel samples -4, -2, 0, +2: the step across zero is
	// 7 DAC steps larger than the others.
	Ym2612 ym;
	ym.SetMuteMask(0x1F);   // only channel 6, so no offsets from the idle channels
	WriteRegister(ym, 0, 0x2B, 0x80);
	std::array<double, 4> levels = {};
	for (uint32_t i = 0; i < 4; i++)
	{
		WriteRegister(ym, 0, 0x2A, static_cast<uint8_t>(0x7E + i));
		levels[i] = Render(ym, 1)[0];
	}
	CHECK(levels[0] == -7.0);
	CHECK(levels[1] == -5.0);
	CHECK(levels[2] == 4.0);
	CHECK(levels[3] == 6.0);

	ym.SetLadderEffectEnabled(false);
	for (uint32_t i = 0; i < 4; i++)
	{
		WriteRegister(ym, 0, 0x2A, static_cast<uint8_t>(0x7E + i));
		levels[i] = Render(ym, 1)[0];
	}
	CHECK(levels[0] == -4.0);
	CHECK(levels[1] == -2.0);
	CHECK(levels[2] == 0.0);
	CHECK(levels[3] == 2.0);
}

TEST_CASE("YM2612 six channels at full volume use the int16 range without wrapping")
{
	for (bool ladder : { true, false })
	{
		Ym2612 ym;
		ym.SetLadderEffectEnabled(ladder);
		for (uint32_t channel = 0; channel < 6; channel++)
		{
			SetupVoice(ym, channel);
			for (uint32_t op = 0; op < 4; op++)
				WriteOperator(ym, channel, op, 0x40, 0);
			SetFrequency(ym, channel, 1024, 5);
		}
		for (uint32_t channel = 0; channel < 6; channel++)
			SetKeys(ym, channel, 0xF);

		int32_t maximum = 0;
		int32_t minimum = 0;
		int16_t previous = 0;
		for (uint32_t i = 0; i < 640; i++)
		{
			int16_t left = 0;
			int16_t right = 0;
			ym.Clock(left, right);
			maximum = std::max<int32_t>(maximum, left);
			minimum = std::min<int32_t>(minimum, left);
			// All channels are in phase and saturated, so the sum is a clipped wave: it never jumps
			// from one rail to the other in a single sample the way a wrapped sum would.
			if (i > 0)
				CHECK(std::abs(left - previous) < 40000);
			previous = left;
			CHECK(left == right);
		}
		CHECK(maximum == (ladder ? 6 * 259 * 21 : 6 * 255 * 21));
		CHECK(minimum == (ladder ? -6 * 259 * 21 : -6 * 256 * 21));
	}
}

TEST_CASE("YM2612 DAC replaces channel 6 while enabled")
{
	Ym2612 ym;
	SetupSine(ym, 5);
	SetKeys(ym, 5, 0x1);
	CHECK(Peak(Render(ym, 640)) == 256.0);

	// Enabled: the output is the DAC value, as a signed 8-bit sample in the top of the 9-bit range.
	WriteRegister(ym, 0, 0x2B, 0x80);
	for (uint8_t value : { 0x80, 0x00, 0xFF, 0x40, 0xC1, 0x7F })
	{
		WriteRegister(ym, 0, 0x2A, value);
		Stereo output = RenderStereo(ym, 64);
		double expected = (static_cast<int32_t>(value) - 128) * 2.0;
		for (size_t i = 0; i < 64; i++)
		{
			CHECK(output.Left[i] == expected);
			CHECK(output.Right[i] == expected);
		}
	}

	// The DAC follows channel 6's panning.
	WriteRegister(ym, 1, 0xB6, 0x40);
	WriteRegister(ym, 0, 0x2A, 0xF0);
	Stereo panned = RenderStereo(ym, 16);
	CHECK(AllZero(panned.Left, 0, 16));
	CHECK(panned.Right[0] == 224.0);
	WriteRegister(ym, 1, 0xB6, 0xC0);

	// The other channels are not affected.
	SetupSine(ym, 0);
	SetFrequency(ym, 0, 1024, 5);
	SetKeys(ym, 0, 0x1);
	WriteRegister(ym, 0, 0x2A, 0x80);
	CHECK(Peak(Render(ym, 640)) == 256.0);
	SetKeys(ym, 0, 0x0);
	Render(ym, 640);

	// Disabled again: the FM voice, which kept running underneath, is back.
	WriteRegister(ym, 0, 0x2B, 0x00);
	std::vector<double> samples = Render(ym, 6400);
	CHECK(Peak(samples) == 256.0);
	CHECK(MeasureFrequency(samples) == doctest::Approx(1.0 / 64.0).epsilon(0.0005));
}

TEST_CASE("YM2612 SSG-EG shapes repeat, alternate and hold as specified")
{
	struct Shape
	{
		std::vector<double> Peaks;
		uint32_t JumpsUp = 0;      // from near silence to near full level between adjacent windows
		uint32_t DropsDown = 0;    // the opposite
		uint32_t Swings = 0;       // number of times the level travelled from one extreme to the other
		double First = 0.0;
		double FinalMinimum = 0.0;
		double FinalMaximum = 0.0;
	};

	// Decay and sustain rate 16 (rate 34 with key scaling): 0.75 steps per update, 4 per step in
	// SSG-EG mode, so one 0x200 segment takes 171 updates of 24 samples: 64 carrier cycles.
	auto run = [](uint8_t ssgEg)
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x60, 16);
		WriteOperator(ym, 0, 0, 0x70, 16);
		WriteOperator(ym, 0, 0, 0x80, 0xFF);
		WriteOperator(ym, 0, 0, 0x90, ssgEg);
		SetKeys(ym, 0, 0x1);

		Shape shape;
		shape.Peaks = WindowPeaks(Render(ym, 64 * 480));
		shape.First = shape.Peaks[0];
		bool wasHigh = shape.Peaks[0] >= 128.0;
		for (size_t i = 1; i < shape.Peaks.size(); i++)
		{
			if (shape.Peaks[i - 1] <= 40.0 && shape.Peaks[i] >= 180.0)
				shape.JumpsUp++;
			if (shape.Peaks[i - 1] >= 180.0 && shape.Peaks[i] <= 40.0)
				shape.DropsDown++;
			if (wasHigh && shape.Peaks[i] <= 4.0)
			{
				wasHigh = false;
				shape.Swings++;
			}
			else if (!wasHigh && shape.Peaks[i] >= 240.0)
			{
				wasHigh = true;
				shape.Swings++;
			}
		}
		shape.FinalMinimum = *std::min_element(shape.Peaks.end() - 150, shape.Peaks.end());
		shape.FinalMaximum = *std::max_element(shape.Peaks.end() - 150, shape.Peaks.end());
		return shape;
	};

	SUBCASE("0x08 repeats a falling ramp")
	{
		Shape shape = run(0x08);
		CHECK(shape.First >= 240.0);
		CHECK(shape.JumpsUp >= 6);
		CHECK(shape.DropsDown == 0);
	}
	SUBCASE("0x09 falls once and stays silent")
	{
		Shape shape = run(0x09);
		CHECK(shape.First >= 240.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.Swings == 1);
		CHECK(shape.FinalMaximum == 0.0);
	}
	SUBCASE("0x0A alternates falling and rising ramps")
	{
		Shape shape = run(0x0A);
		CHECK(shape.First >= 240.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.DropsDown == 0);
		CHECK(shape.Swings >= 6);
	}
	SUBCASE("0x0B falls once, then jumps to full level and holds")
	{
		Shape shape = run(0x0B);
		CHECK(shape.First >= 240.0);
		CHECK(shape.JumpsUp == 1);
		CHECK(shape.DropsDown == 0);
		CHECK(shape.FinalMinimum == 256.0);
	}
	SUBCASE("0x0C repeats a rising ramp")
	{
		Shape shape = run(0x0C);
		CHECK(shape.First <= 2.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.DropsDown >= 6);
	}
	SUBCASE("0x0D rises once and holds at full level")
	{
		Shape shape = run(0x0D);
		CHECK(shape.First <= 2.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.DropsDown == 0);
		CHECK(shape.Swings == 1);
		CHECK(shape.FinalMinimum == 256.0);
	}
	SUBCASE("0x0E alternates rising and falling ramps")
	{
		Shape shape = run(0x0E);
		CHECK(shape.First <= 2.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.DropsDown == 0);
		CHECK(shape.Swings >= 6);
	}
	SUBCASE("0x0F rises once, then drops to silence and stays there")
	{
		Shape shape = run(0x0F);
		CHECK(shape.First <= 2.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.DropsDown == 1);
		CHECK(shape.FinalMaximum == 0.0);
	}
	SUBCASE("without the enable bit the envelope is a plain decay")
	{
		Shape shape = run(0x07);
		CHECK(shape.First >= 240.0);
		CHECK(shape.JumpsUp == 0);
		CHECK(shape.Swings == 1);
		// Four times slower than the SSG-EG shapes: by the end only the last truncation step is left.
		CHECK(shape.FinalMaximum <= 1.0);
	}
}

TEST_CASE("YM2612 SSG-EG segments are four times as fast as the plain envelope")
{
	auto samplesUntilQuiet = [](uint8_t ssgEg)
	{
		Ym2612 ym;
		SetupSine(ym);
		WriteOperator(ym, 0, 0, 0x60, 16);
		WriteOperator(ym, 0, 0, 0x70, 16);
		WriteOperator(ym, 0, 0, 0x80, 0xFF);
		WriteOperator(ym, 0, 0, 0x90, ssgEg);
		SetKeys(ym, 0, 0x1);
		std::vector<double> peaks = WindowPeaks(Render(ym, 64 * 400));
		for (size_t i = 0; i < peaks.size(); i++)
		{
			// 24 dB down
			if (peaks[i] <= 16.0)
				return static_cast<double>(i);
		}
		return 0.0;
	};

	double plain = samplesUntilQuiet(0x00);
	double ssg = samplesUntilQuiet(0x09);
	CHECK(ssg > 0.0);
	CHECK(plain / ssg == doctest::Approx(4.0).epsilon(0.1));
}

TEST_CASE("YM2612 channel 3 special mode gives each operator its own frequency")
{
	// Operator periods in samples: S1 32, S2 16, S3 128, S4 (the channel frequency) 64.
	auto render = [](uint8_t mode)
	{
		Ym2612 ym;
		ym.SetLadderEffectEnabled(false);
		SetupVoice(ym, 2);
		for (uint32_t op = 0; op < 4; op++)
			WriteOperator(ym, 2, op, 0x40, 16);
		SetFrequency(ym, 2, 1024, 5);
		WriteRegister(ym, 0, 0xAD, static_cast<uint8_t>((6 << 3) | 4));   // S1
		WriteRegister(ym, 0, 0xA9, 0x00);
		WriteRegister(ym, 0, 0xAE, static_cast<uint8_t>((7 << 3) | 4));   // S2
		WriteRegister(ym, 0, 0xAA, 0x00);
		WriteRegister(ym, 0, 0xAC, static_cast<uint8_t>((4 << 3) | 4));   // S3
		WriteRegister(ym, 0, 0xA8, 0x00);
		WriteRegister(ym, 0, 0x27, mode);
		SetKeys(ym, 2, 0xF);
		return Render(ym, 1280);
	};

	std::vector<double> normal = render(0x00);
	CHECK(Amplitude(normal, 1.0 / 64.0) == doctest::Approx(252.0).epsilon(0.03));
	CHECK(Amplitude(normal, 1.0 / 32.0) < 1.5);
	CHECK(Amplitude(normal, 1.0 / 16.0) < 1.5);
	CHECK(Amplitude(normal, 1.0 / 128.0) < 1.5);

	std::vector<double> special = render(0x40);
	CHECK(Amplitude(special, 1.0 / 64.0) == doctest::Approx(63.0).epsilon(0.05));
	CHECK(Amplitude(special, 1.0 / 32.0) == doctest::Approx(63.0).epsilon(0.05));
	CHECK(Amplitude(special, 1.0 / 16.0) == doctest::Approx(63.0).epsilon(0.05));
	CHECK(Amplitude(special, 1.0 / 128.0) == doctest::Approx(63.0).epsilon(0.05));

	// Which register feeds which operator: key them one at a time.
	const std::array<double, 4> periods = { 32.0, 16.0, 128.0, 64.0 };
	for (uint32_t op = 0; op < 4; op++)
	{
		CAPTURE(op);
		Ym2612 ym;
		ym.SetLadderEffectEnabled(false);
		SetupVoice(ym, 2);
		for (uint32_t i = 0; i < 4; i++)
			WriteOperator(ym, 2, i, 0x40, 0);
		SetFrequency(ym, 2, 1024, 5);
		WriteRegister(ym, 0, 0xAD, static_cast<uint8_t>((6 << 3) | 4));
		WriteRegister(ym, 0, 0xA9, 0x00);
		WriteRegister(ym, 0, 0xAE, static_cast<uint8_t>((7 << 3) | 4));
		WriteRegister(ym, 0, 0xAA, 0x00);
		WriteRegister(ym, 0, 0xAC, static_cast<uint8_t>((4 << 3) | 4));
		WriteRegister(ym, 0, 0xA8, 0x00);
		WriteRegister(ym, 0, 0x27, 0x40);
		SetKeys(ym, 2, static_cast<uint8_t>(1u << op));
		CHECK(MeasureFrequency(Render(ym, 12800)) == doctest::Approx(1.0 / periods[op]).epsilon(0.0005));
		CHECK(ym.GetChannelInfo(2).FrequencyRatio[op] == doctest::Approx(1.0 / periods[op]).epsilon(1e-9));
	}

	// The other channels never use those registers.
	Ym2612 ym;
	SetupSine(ym, 5);
	WriteRegister(ym, 0, 0xAD, static_cast<uint8_t>((6 << 3) | 4));
	WriteRegister(ym, 0, 0xA9, 0x00);
	WriteRegister(ym, 0, 0x27, 0x40);
	SetKeys(ym, 5, 0x1);
	CHECK(MeasureFrequency(Render(ym, 12800)) == doctest::Approx(1.0 / 64.0).epsilon(0.0005));
}

TEST_CASE("YM2612 CSM mode keys channel 3 on every timer A overflow")
{
	auto render = [](uint8_t mode)
	{
		Ym2612 ym;
		SetupSine(ym, 2);
		// S4 is the audible operator; it uses the channel frequency in every mode. A slow release
		// keeps the short key-on pulse audible.
		WriteOperator(ym, 2, 0, 0x40, 127);
		WriteOperator(ym, 2, 3, 0x40, 0);
		WriteOperator(ym, 2, 3, 0x80, 0x02);
		WriteRegister(ym, 0, 0x24, 0xE0);   // timer A period 896: 128 samples
		WriteRegister(ym, 0, 0x25, 0x00);
		WriteRegister(ym, 0, 0x27, static_cast<uint8_t>(mode | 0x01));
		return Render(ym, 1280);
	};

	std::vector<double> csm = render(0x80);
	CHECK(AllZero(csm, 0, 128));
	CHECK(Peak(csm, 128, 256) > 200.0);
	CHECK(Peak(csm, 1024, 1280) > 200.0);

	// Timer A running without CSM mode keys nothing.
	std::vector<double> normal = render(0x00);
	CHECK(AllZero(normal, 0, normal.size()));
	std::vector<double> special = render(0x40);
	CHECK(AllZero(special, 0, special.size()));
}

TEST_CASE("YM2612 CSM key-on lasts one sample and restarts the envelope each time")
{
	Ym2612 ym;
	SetupSine(ym, 2);
	WriteOperator(ym, 2, 0, 0x40, 127);
	WriteOperator(ym, 2, 3, 0x40, 0);
	WriteOperator(ym, 2, 3, 0x80, 0x0C);   // quick release
	WriteRegister(ym, 0, 0x24, 0x00);      // timer A period 0: 1024 samples
	WriteRegister(ym, 0, 0x27, 0x81);

	Render(ym, 1024);
	CHECK(ym.GetChannelInfo(2).KeyOnMask == 0xF);
	CHECK(ym.GetChannelInfo(2).Attenuation[3] == 0);
	Render(ym, 1);
	CHECK(ym.GetChannelInfo(2).KeyOnMask == 0x0);
	CHECK(ym.GetChannelInfo(2).Phase[3] == Ym2612::EnvelopePhase::Release);

	Render(ym, 1000);
	CHECK(ym.GetChannelInfo(2).Attenuation[3] > 0x100);
	Render(ym, 23);
	CHECK(ym.GetChannelInfo(2).Attenuation[3] == 0);
}

TEST_CASE("YM2612 mute mask silences only the selected channels")
{
	Ym2612 ym;
	SetupSine(ym, 0);
	SetupSine(ym, 4);
	SetFrequency(ym, 4, 1024, 6);   // period 32
	WriteOperator(ym, 0, 0, 0x40, 8);
	WriteOperator(ym, 4, 0, 0x40, 8);
	SetKeys(ym, 0, 0x1);
	SetKeys(ym, 4, 0x1);

	std::vector<double> both = Render(ym, 1280);
	CHECK(Amplitude(both, 1.0 / 64.0) > 120.0);
	CHECK(Amplitude(both, 1.0 / 32.0) > 120.0);

	ym.SetMuteMask(0x01);
	CHECK(ym.GetMuteMask() == 0x01);
	CHECK(ym.GetChannelInfo(0).Muted);
	CHECK_FALSE(ym.GetChannelInfo(4).Muted);
	std::vector<double> second = Render(ym, 1280);
	CHECK(Amplitude(second, 1.0 / 64.0) < 1.0);
	CHECK(Amplitude(second, 1.0 / 32.0) > 120.0);

	ym.SetMuteMask(0x10);
	std::vector<double> first = Render(ym, 1280);
	CHECK(Amplitude(first, 1.0 / 64.0) > 120.0);
	CHECK(Amplitude(first, 1.0 / 32.0) < 1.0);

	ym.SetMuteMask(0x3F);
	std::vector<double> none = Render(ym, 1280);
	CHECK(AllZero(none, 0, none.size()));

	// Muting does not stop the channel: it comes back in step.
	ym.SetMuteMask(0x00);
	CHECK(Amplitude(Render(ym, 1280), 1.0 / 64.0) > 120.0);
}

TEST_CASE("YM2612 channel info reports the audible state of a channel")
{
	Ym2612 ym;
	SetupSine(ym, 3);
	WriteRegister(ym, 1, 0xB0, 0x2C);
	WriteRegister(ym, 1, 0xB4, 0x80);
	SetKeys(ym, 3, 0x1);
	double peak = 0.0;
	for (uint32_t i = 0; i < 64; i++)
	{
		Render(ym, 1);
		peak = std::max(peak, std::abs(static_cast<double>(ym.GetChannelInfo(3).Output)));
	}

	Ym2612::ChannelInfo info = ym.GetChannelInfo(3);
	CHECK(info.FNumber == 1024);
	CHECK(info.Block == 5);
	CHECK(info.Algorithm == 4);
	CHECK(info.Feedback == 5);
	CHECK(info.KeyOnMask == 0x1);
	CHECK(info.PanLeft);
	CHECK_FALSE(info.PanRight);
	CHECK(info.Attenuation[0] == 0);
	CHECK(info.Attenuation[1] == Ym2612::MaxAttenuation);
	CHECK(info.FrequencyRatio[0] == doctest::Approx(1.0 / 64.0));
	// S1 is a modulator in algorithm 4, and its carrier S2 is not keyed.
	CHECK(peak == 0.0);
}

TEST_CASE("YM2612 reset restores the power-on state but keeps host-side settings")
{
	Ym2612 ym;
	SetupSine(ym);
	ym.SetMuteMask(0x20);
	SetKeys(ym, 0, 0x1);
	WriteRegister(ym, 0, 0x27, 0x0F);
	Render(ym, 5000);

	ym.Reset();
	CHECK(ym.ReadStatus() == 0);
	CHECK(ym.GetChannelInfo(0).KeyOnMask == 0);
	CHECK(ym.GetRegister(0, 0x40) == 0);
	CHECK(ym.GetChannelInfo(0).PanLeft);
	CHECK(ym.GetChannelInfo(0).PanRight);
	CHECK_FALSE(ym.IsLadderEffectEnabled());
	CHECK(ym.GetMuteMask() == 0x20);
	std::vector<double> samples = Render(ym, 100);
	CHECK(AllZero(samples, 0, 100));
}

namespace {

	// Deterministic register traffic that touches every part of the chip.
	class RegisterStream
	{
	public:
		explicit RegisterStream(uint32_t seed)
			: m_Seed(seed)
		{
		}

		uint32_t Next()
		{
			m_Seed = m_Seed * 1664525u + 1013904223u;
			return m_Seed >> 8;
		}

		// Applies a burst of writes and returns the number of samples to run before the next burst.
		uint32_t Step(Ym2612& ym)
		{
			uint32_t writes = Next() % 6;
			for (uint32_t i = 0; i < writes; i++)
			{
				uint32_t kind = Next() % 8;
				uint8_t part = static_cast<uint8_t>(Next() & 1);
				uint8_t value = static_cast<uint8_t>(Next());
				if (kind == 0)
					WriteRegister(ym, 0, 0x28, value);
				else if (kind == 1)
					WriteRegister(ym, 0, static_cast<uint8_t>(0x20 + Next() % 16), value);
				else if (kind == 2)
					WriteRegister(ym, part, static_cast<uint8_t>(0xA0 + Next() % 0x18), value);
				else
					WriteRegister(ym, part, static_cast<uint8_t>(0x30 + Next() % 0x70), value);
			}
			return 1 + Next() % 200;
		}
	private:
		uint32_t m_Seed;
	};

}

TEST_CASE("YM2612 output is identical for two instances fed the same register stream")
{
	Ym2612 first;
	Ym2612 second;
	RegisterStream firstStream(12345);
	RegisterStream secondStream(12345);

	uint64_t energy = 0;
	for (uint32_t burst = 0; burst < 1500; burst++)
	{
		uint32_t samples = firstStream.Step(first);
		REQUIRE(secondStream.Step(second) == samples);
		for (uint32_t i = 0; i < samples; i++)
		{
			int16_t firstLeft = 0;
			int16_t firstRight = 0;
			int16_t secondLeft = 0;
			int16_t secondRight = 0;
			first.Clock(firstLeft, firstRight);
			second.Clock(secondLeft, secondRight);
			REQUIRE(firstLeft == secondLeft);
			REQUIRE(firstRight == secondRight);
			energy += static_cast<uint64_t>(std::abs(firstLeft)) + static_cast<uint64_t>(std::abs(firstRight));
		}
		REQUIRE(first.ReadStatus() == second.ReadStatus());
	}
	// The stream really made sound, so the comparison was not of two silences.
	CHECK(energy > 100000000ull);
}

TEST_CASE("YM2612 state can be saved mid-stream and restored into another instance")
{
	Ym2612 original;
	RegisterStream stream(777);
	int16_t left = 0;
	int16_t right = 0;
	for (uint32_t burst = 0; burst < 400; burst++)
	{
		uint32_t samples = stream.Step(original);
		for (uint32_t i = 0; i < samples; i++)
			original.Clock(left, right);
	}

	// Stop between an address write and its data write, so the latches matter too.
	original.Write(2, 0xB1);

	Ym2612::State saved = original.GetState();
	Ym2612 restored;
	restored.SetState(saved);
	RegisterStream restoredStream = stream;

	original.Write(3, 0xF2);
	restored.Write(3, 0xF2);
	CHECK(restored.GetRegister(1, 0xB1) == 0xF2);

	bool heardSomething = false;
	for (uint32_t burst = 0; burst < 600; burst++)
	{
		uint32_t samples = stream.Step(original);
		REQUIRE(restoredStream.Step(restored) == samples);
		for (uint32_t i = 0; i < samples; i++)
		{
			int16_t restoredLeft = 0;
			int16_t restoredRight = 0;
			original.Clock(left, right);
			restored.Clock(restoredLeft, restoredRight);
			REQUIRE(left == restoredLeft);
			REQUIRE(right == restoredRight);
			heardSomething |= left != 0 && left != 24 * Ym2612::OutputScale;
		}
		REQUIRE(original.ReadStatus() == restored.ReadStatus());
	}
	CHECK(heardSomething);

	// Restoring the saved state rewinds the original as well.
	original.SetState(saved);
	Ym2612 again;
	again.SetState(saved);
	for (uint32_t i = 0; i < 2000; i++)
	{
		int16_t againLeft = 0;
		int16_t againRight = 0;
		original.Clock(left, right);
		again.Clock(againLeft, againRight);
		REQUIRE(left == againLeft);
		REQUIRE(right == againRight);
	}
}
