#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Psg.h"

#include <cmath>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {

	void SetTone(Psg& psg, uint32_t channel, uint16_t period)
	{
		psg.Write(static_cast<uint8_t>(0x80 | (channel << 5) | (period & 0x0F)));
		psg.Write(static_cast<uint8_t>((period >> 4) & 0x3F));
	}

	void SetAttenuation(Psg& psg, uint32_t channel, uint8_t attenuation)
	{
		psg.Write(static_cast<uint8_t>(0x90 | (channel << 5) | (attenuation & 0x0F)));
	}

	void SetNoise(Psg& psg, uint8_t control)
	{
		psg.Write(static_cast<uint8_t>(0xE0 | (control & 0x07)));
	}

	std::vector<int16_t> Render(Psg& psg, size_t count)
	{
		std::vector<int16_t> samples;
		samples.reserve(count);
		for (size_t i = 0; i < count; i++)
			samples.push_back(psg.Clock());
		return samples;
	}

	// Sample indices at which the output goes from zero to non-zero.
	std::vector<size_t> RisingEdges(const std::vector<int16_t>& samples)
	{
		std::vector<size_t> edges;
		for (size_t i = 1; i < samples.size(); i++)
		{
			if (samples[i - 1] == 0 && samples[i] != 0)
				edges.push_back(i);
		}
		return edges;
	}

	// The white-noise recurrence on its own: 16 bits, shift right, new top bit = bit 0 XOR bit 3.
	uint16_t StepWhiteNoise(uint16_t shiftRegister)
	{
		uint16_t feedback = (shiftRegister ^ (shiftRegister >> 3)) & 1;
		return static_cast<uint16_t>((shiftRegister >> 1) | (feedback << 15));
	}

}

TEST_CASE("PSG is silent after reset")
{
	Psg psg;
	for (uint32_t channel = 0; channel < Psg::ChannelCount; channel++)
		CHECK(psg.GetAttenuation(channel) == 15);
	for (int16_t sample : Render(psg, 5000))
		CHECK(sample == 0);
}

TEST_CASE("PSG tone period N toggles the output every N samples")
{
	for (uint16_t period : { 2, 3, 10, 254, 0x3FF })
	{
		CAPTURE(period);
		Psg psg;
		SetTone(psg, 0, period);
		SetAttenuation(psg, 0, 0);
		std::vector<int16_t> samples = Render(psg, static_cast<size_t>(period) * 40 + 8);

		std::vector<size_t> edges = RisingEdges(samples);
		REQUIRE(edges.size() >= 18);
		// Frequency = sample rate / (2 * N): for an NTSC console 3579545 / (32 * N) Hz.
		for (size_t i = 2; i < edges.size(); i++)
			CHECK(edges[i] - edges[i - 1] == 2u * period);

		// Square wave with a 50 % duty cycle between 0 and the channel volume.
		size_t high = 0;
		for (size_t i = edges[1]; i < edges[17]; i++)
		{
			CHECK((samples[i] == 0 || samples[i] == Psg::MaxVolume));
			high += samples[i] != 0;
		}
		CHECK(high == 16u * period);
	}
}

TEST_CASE("PSG tone period 0 behaves as period 1")
{
	for (uint16_t period : { 0, 1 })
	{
		CAPTURE(period);
		Psg psg;
		SetTone(psg, 1, 1000);
		SetAttenuation(psg, 1, 0);
		Render(psg, 10);
		SetTone(psg, 1, period);
		// The counter finishes the period it had already started before the new one takes effect.
		Render(psg, 1000);
		std::vector<int16_t> samples = Render(psg, 200);
		for (size_t i = 1; i < samples.size(); i++)
			CHECK((samples[i] != 0) != (samples[i - 1] != 0));
	}
}

TEST_CASE("PSG channels have independent periods and are summed")
{
	Psg psg;
	SetTone(psg, 0, 5);
	SetTone(psg, 1, 7);
	SetTone(psg, 2, 11);
	SetAttenuation(psg, 0, 0);
	SetAttenuation(psg, 1, 4);
	SetAttenuation(psg, 2, 8);
	std::vector<int16_t> mixed = Render(psg, 5 * 7 * 11 * 4);

	for (uint32_t channel = 0; channel < 3; channel++)
	{
		CAPTURE(channel);
		Psg solo;
		SetTone(solo, 0, 5);
		SetTone(solo, 1, 7);
		SetTone(solo, 2, 11);
		SetAttenuation(solo, channel, static_cast<uint8_t>(channel * 4));
		std::vector<size_t> edges = RisingEdges(Render(solo, 500));
		REQUIRE(edges.size() > 3);
		const uint32_t periods[3] = { 5, 7, 11 };
		CHECK(edges[2] - edges[1] == 2 * periods[channel]);
	}

	// Every sample of the mix is a sum of a subset of the three channel volumes.
	const int32_t volumes[3] = { Psg::GetVolume(0), Psg::GetVolume(4), Psg::GetVolume(8) };
	bool seen[8] = {};
	for (int16_t sample : mixed)
	{
		bool matched = false;
		for (uint32_t subset = 0; subset < 8; subset++)
		{
			int32_t sum = ((subset & 1) ? volumes[0] : 0) + ((subset & 2) ? volumes[1] : 0) + ((subset & 4) ? volumes[2] : 0);
			if (sample == sum)
			{
				matched = true;
				seen[subset] = true;
			}
		}
		CHECK(matched);
	}
	for (bool subsetSeen : seen)
		CHECK(subsetSeen);
}

TEST_CASE("PSG attenuation steps are 2 dB and step 15 is off")
{
	std::vector<double> levels;
	for (uint8_t attenuation = 0; attenuation < 16; attenuation++)
	{
		Psg psg;
		SetTone(psg, 2, 4);
		SetAttenuation(psg, 2, attenuation);
		int16_t peak = 0;
		for (int16_t sample : Render(psg, 64))
			peak = std::max(peak, sample);
		levels.push_back(peak);
		CHECK(peak == Psg::GetVolume(attenuation));
	}

	CHECK(levels[0] == Psg::MaxVolume);
	CHECK(levels[15] == 0.0);
	for (size_t i = 1; i < 15; i++)
	{
		CAPTURE(i);
		CHECK(20.0 * std::log10(levels[i - 1] / levels[i]) == doctest::Approx(2.0).epsilon(0.01));
	}
	CHECK(20.0 * std::log10(levels[0] / levels[14]) == doctest::Approx(28.0).epsilon(0.002));

	// All four channels at full volume fit in an int16.
	CHECK(4 * static_cast<int32_t>(Psg::MaxVolume) <= 32767);
}

TEST_CASE("PSG latch byte selects the register and data bytes go to the latched register")
{
	Psg psg;

	// Tone: latch carries the low 4 bits, the data byte the high 6.
	psg.Write(0x80 | 0x20 | 0x0E);   // channel 1 tone, low nibble 0xE
	CHECK(psg.GetTonePeriod(1) == 0x00E);
	psg.Write(0x2B);
	CHECK(psg.GetTonePeriod(1) == 0x2BE);
	// Another data byte rewrites the high bits of the same register.
	psg.Write(0x3F);
	CHECK(psg.GetTonePeriod(1) == 0x3FE);
	// A latch byte changes only the low nibble.
	psg.Write(0x80 | 0x20 | 0x01);
	CHECK(psg.GetTonePeriod(1) == 0x3F1);
	CHECK(psg.GetTonePeriod(0) == 0);
	CHECK(psg.GetTonePeriod(2) == 0);

	// Volume: 4 bits; a data byte after a volume latch rewrites the volume.
	psg.Write(0x90 | 0x40 | 0x03);   // channel 2 volume
	CHECK(psg.GetAttenuation(2) == 3);
	psg.Write(0x09);
	CHECK(psg.GetAttenuation(2) == 9);
	CHECK(psg.GetTonePeriod(2) == 0);
	CHECK(psg.GetTonePeriod(1) == 0x3F1);

	// Noise control: 3 bits, from the latch byte or a following data byte.
	psg.Write(0xE0 | 0x05);
	CHECK(psg.GetNoiseControl() == 5);
	psg.Write(0x02);
	CHECK(psg.GetNoiseControl() == 2);
	psg.Write(0xF0 | 0x07);
	CHECK(psg.GetAttenuation(3) == 7);
	CHECK(psg.GetNoiseControl() == 2);

	// The latch survives until the next latch byte.
	psg.Write(0x80 | 0x00 | 0x04);
	psg.Write(0x10);
	CHECK(psg.GetTonePeriod(0) == 0x104);
	CHECK(psg.GetAttenuation(0) == 15);
}

TEST_CASE("PSG white noise shift register has the period of its polynomial")
{
	// Taps on bits 0 and 3 of a 16-bit register correspond to x^16 + x^13 + 1, which factors into a
	// degree-3 and a degree-13 primitive polynomial: sequences have period lcm(2^3 - 1, 2^13 - 1) =
	// 7 * 8191 = 57337 (or a divisor). Check the recurrence itself first, then the chip against it.
	constexpr uint32_t c_ExpectedPeriod = 7 * 8191;
	uint16_t reference = Psg::NoiseSeed;
	uint32_t referencePeriod = 0;
	do
	{
		reference = StepWhiteNoise(reference);
		referencePeriod++;
	}
	while (reference != Psg::NoiseSeed && referencePeriod < 100000);
	REQUIRE(referencePeriod == c_ExpectedPeriod);

	// Clock the register from tone 3 at its fastest (one shift every 2 samples) and record the output bit.
	Psg psg;
	SetTone(psg, 2, 1);
	SetNoise(psg, 0x07);
	SetAttenuation(psg, 3, 0);
	CHECK(psg.GetNoiseShiftRegister() == Psg::NoiseSeed);

	std::vector<uint8_t> bits;
	uint32_t shifts = 0;
	uint32_t period = 0;
	uint16_t expected = Psg::NoiseSeed;
	uint16_t previous = psg.GetNoiseShiftRegister();
	while (shifts < 2 * c_ExpectedPeriod + 100)
	{
		int16_t sample = psg.Clock();
		uint16_t current = psg.GetNoiseShiftRegister();
		if (current != previous)
		{
			shifts++;
			expected = StepWhiteNoise(expected);
			REQUIRE(current == expected);
			if (current == Psg::NoiseSeed && period == 0)
				period = shifts;
			previous = current;
			bits.push_back(sample != 0);
			// The output is bit 0 of the register.
			REQUIRE((sample != 0) == ((current & 1) != 0));
		}
	}
	CHECK(period == c_ExpectedPeriod);

	// The audible bit stream has the same period and no shorter one.
	auto repeatsWith = [&](uint32_t candidate)
	{
		for (size_t i = 0; i + candidate < bits.size(); i++)
		{
			if (bits[i] != bits[i + candidate])
				return false;
		}
		return true;
	};
	CHECK(repeatsWith(c_ExpectedPeriod));
	CHECK_FALSE(repeatsWith(8191));
	CHECK_FALSE(repeatsWith(7));
	CHECK_FALSE(repeatsWith(1));

	// Roughly half of the bits are set, as for any maximal-length factor.
	size_t ones = 0;
	for (size_t i = 0; i < c_ExpectedPeriod; i++)
		ones += bits[i];
	CHECK(ones > c_ExpectedPeriod * 45 / 100);
	CHECK(ones < c_ExpectedPeriod * 55 / 100);
}

TEST_CASE("PSG periodic noise outputs one pulse every 16 shifts")
{
	Psg psg;
	SetTone(psg, 2, 1);
	SetNoise(psg, 0x03);
	SetAttenuation(psg, 3, 0);
	std::vector<int16_t> samples = Render(psg, 2 * 16 * 20);

	// One shift per 2 samples: a pulse of 2 samples every 32.
	std::vector<size_t> edges = RisingEdges(samples);
	REQUIRE(edges.size() >= 18);
	for (size_t i = 1; i < edges.size(); i++)
		CHECK(edges[i] - edges[i - 1] == 32);
	size_t high = 0;
	for (size_t i = edges[0]; i < edges[16]; i++)
		high += samples[i] != 0;
	CHECK(high == 16 * 2);
}

TEST_CASE("PSG noise rates shift every 32, 64 and 128 samples")
{
	for (uint8_t rate = 0; rate < 3; rate++)
	{
		CAPTURE(rate);
		Psg psg;
		SetNoise(psg, rate);   // periodic, so the output is one pulse per 16 shifts
		SetAttenuation(psg, 3, 0);
		uint32_t samplesPerShift = 32u << rate;
		std::vector<int16_t> samples = Render(psg, samplesPerShift * 16 * 6);
		std::vector<size_t> edges = RisingEdges(samples);
		REQUIRE(edges.size() >= 4);
		for (size_t i = 2; i < edges.size(); i++)
			CHECK(edges[i] - edges[i - 1] == samplesPerShift * 16);

		// The pulse lasts exactly one shift.
		size_t high = 0;
		for (size_t i = edges[1]; i < edges[2]; i++)
			high += samples[i] != 0;
		CHECK(high == samplesPerShift);
	}
}

TEST_CASE("PSG noise rate 3 shifts once per cycle of tone channel 3")
{
	for (uint16_t period : { 3, 20, 100 })
	{
		CAPTURE(period);
		Psg psg;
		SetTone(psg, 2, period);
		SetNoise(psg, 0x03);
		SetAttenuation(psg, 3, 0);
		// Tone 3 itself stays silent; only its frequency is borrowed.
		std::vector<int16_t> samples = Render(psg, static_cast<size_t>(period) * 2 * 16 * 5);
		std::vector<size_t> edges = RisingEdges(samples);
		REQUIRE(edges.size() >= 3);
		for (size_t i = 1; i < edges.size(); i++)
			CHECK(edges[i] - edges[i - 1] == static_cast<size_t>(period) * 2 * 16);
	}
}

TEST_CASE("PSG writing the noise register reseeds the shift register")
{
	Psg psg;
	SetNoise(psg, 0x04);
	Render(psg, 32 * 50);
	CHECK(psg.GetNoiseShiftRegister() != Psg::NoiseSeed);
	SetNoise(psg, 0x04);
	CHECK(psg.GetNoiseShiftRegister() == Psg::NoiseSeed);

	// Writing another register does not.
	Render(psg, 32 * 50);
	uint16_t before = psg.GetNoiseShiftRegister();
	SetAttenuation(psg, 3, 2);
	SetTone(psg, 0, 100);
	CHECK(psg.GetNoiseShiftRegister() == before);
}

TEST_CASE("PSG mute mask silences selected channels and survives reset")
{
	Psg psg;
	SetTone(psg, 0, 4);
	SetAttenuation(psg, 0, 0);
	SetNoise(psg, 0x04);
	SetAttenuation(psg, 3, 0);

	psg.SetMuteMask(0x09);
	for (int16_t sample : Render(psg, 4000))
		CHECK(sample == 0);

	psg.SetMuteMask(0x08);
	bool heard = false;
	for (int16_t sample : Render(psg, 100))
	{
		CHECK((sample == 0 || sample == Psg::MaxVolume));
		heard |= sample != 0;
	}
	CHECK(heard);

	psg.Reset();
	CHECK(psg.GetMuteMask() == 0x08);
	CHECK(psg.GetTonePeriod(0) == 0);
	CHECK(psg.GetAttenuation(0) == 15);
}

TEST_CASE("PSG output is deterministic and its state can be saved and restored")
{
	auto drive = [](Psg& psg, uint32_t& seed)
	{
		seed = seed * 1664525u + 1013904223u;
		if ((seed >> 28) < 6)
			psg.Write(static_cast<uint8_t>(seed >> 16));
	};

	Psg first;
	Psg second;
	uint32_t firstSeed = 99;
	uint32_t secondSeed = 99;
	int64_t energy = 0;
	for (uint32_t i = 0; i < 100000; i++)
	{
		drive(first, firstSeed);
		drive(second, secondSeed);
		int16_t sample = first.Clock();
		REQUIRE(sample == second.Clock());
		energy += sample;
	}
	CHECK(energy > 1000000);

	Psg::State saved = first.GetState();
	Psg restored;
	restored.SetState(saved);
	uint32_t restoredSeed = firstSeed;
	for (uint32_t i = 0; i < 100000; i++)
	{
		drive(first, firstSeed);
		drive(restored, restoredSeed);
		REQUIRE(first.Clock() == restored.Clock());
	}
}
