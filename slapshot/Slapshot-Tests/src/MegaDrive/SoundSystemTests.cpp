#include <doctest/doctest.h>

#include "Slapshot/Core/Sha1.h"
#include "Slapshot/MegaDrive/Console.h"
#include "Slapshot/MegaDrive/SoundSystem.h"

#include <cmath>
#include <string>

using namespace Slapshot;
using namespace Slapshot::MegaDrive;

namespace {

	constexpr uint32_t FrameClocks = 262 * 3420;

	// RMS around the mean: ignores the slowly decaying DC step of the YM2612's ladder offset.
	double AcRms(const std::vector<float>& samples)
	{
		double mean = 0.0;
		for (float sample : samples)
			mean += sample;
		mean /= static_cast<double>(samples.size());
		double sum = 0.0;
		for (float sample : samples)
			sum += (sample - mean) * (sample - mean);
		return std::sqrt(sum / static_cast<double>(samples.size()));
	}

	double Rms(const std::vector<float>& samples, size_t start = 0)
	{
		double sum = 0.0;
		for (size_t i = start; i < samples.size(); i++)
			sum += static_cast<double>(samples[i]) * samples[i];
		return std::sqrt(sum / static_cast<double>(samples.size() - start));
	}

	std::vector<float> Drain(const Ref<AudioStreamBuffer>& stream)
	{
		std::vector<float> samples(static_cast<size_t>(stream->GetAvailable()) * 2);
		stream->Read(samples.data(), stream->GetAvailable());
		return samples;
	}

	// Channel 1, algorithm 7, operator 4 only, maximum attack, keyed on: a sine.
	void KeyOnSine(SoundSystem& sound, uint32_t time)
	{
		auto reg = [&](uint8_t address, uint8_t value)
		{
			sound.WriteYm(time, 0, address);
			sound.WriteYm(time, 1, value);
		};
		reg(0xB0, 0x07);                 // algorithm 7
		reg(0xB4, 0xC0);                 // both speakers
		for (uint8_t slot : { 0x00, 0x04, 0x08, 0x0C })
		{
			reg(static_cast<uint8_t>(0x30 + slot), 0x01);
			reg(static_cast<uint8_t>(0x40 + slot), slot == 0x0C ? 0x00 : 0x7F);
			reg(static_cast<uint8_t>(0x50 + slot), 0x1F);
			reg(static_cast<uint8_t>(0x80 + slot), 0x0F);
		}
		// f = F-number * 2^(block - 1) * 53267 / 2^20: block 4, F-number 1082 is 439.8 Hz.
		reg(0xA4, 0x24);
		reg(0xA0, 0x3A);
		reg(0x28, 0xF0);                 // key on channel 1, all operators
	}

}

TEST_CASE("SHA-1 matches the standard test vectors")
{
	auto hex = [](std::string_view text) { return Sha1::HexDigest({ reinterpret_cast<const uint8_t*>(text.data()), text.size() }); };
	CHECK(hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
	CHECK(hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
	CHECK(hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
	std::string million(1000000, 'a');
	CHECK(hex(million) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
}

TEST_CASE("NTSC and PAL timing")
{
	Timing ntsc = Timing::For(VideoStandard::NTSC);
	CHECK(ntsc.FrameClocks == 896040);
	CHECK(ntsc.FramesPerSecond == doctest::Approx(59.922).epsilon(0.0001));
	Timing pal = Timing::For(VideoStandard::PAL);
	CHECK(pal.LinesPerFrame == 313);
	CHECK(pal.FramesPerSecond == doctest::Approx(49.701).epsilon(0.0001));
}

TEST_CASE("The sound system produces 48 kHz audio at the console's rate, silence when idle")
{
	SoundSystem sound;
	Ref<AudioStreamBuffer> stream = CreateRef<AudioStreamBuffer>(48000 * 4);
	sound.SetOutput(stream);

	for (int frame = 0; frame < 60; frame++)
		sound.EndFrame(FrameClocks);

	// 60 NTSC frames are 1.0013 s; the resampler holds back a few frames of latency.
	double expected = 60.0 * FrameClocks / 53693175.0 * 48000.0;
	CHECK(static_cast<double>(sound.GetOutputFrameCount()) == doctest::Approx(expected).epsilon(0.002));
	std::vector<float> samples = Drain(stream);
	CHECK(Rms(samples, samples.size() / 2) < 0.001);
}

TEST_CASE("FM writes at a time inside a frame start the sound at that time")
{
	SoundSystem sound;
	Ref<AudioStreamBuffer> stream = CreateRef<AudioStreamBuffer>(48000 * 4);
	sound.SetOutput(stream);

	// Key on half way through the first frame.
	KeyOnSine(sound, FrameClocks / 2);
	for (int frame = 0; frame < 10; frame++)
		sound.EndFrame(FrameClocks);

	std::vector<float> samples = Drain(stream);
	size_t half = static_cast<size_t>(48000.0 * (FrameClocks / 2.0) / 53693175.0);
	// Silent before the key-on (allowing for the filter's spread), loud after it.
	std::vector<float> before(samples.begin(), samples.begin() + static_cast<ptrdiff_t>((half - 64) * 2));
	std::vector<float> after(samples.begin() + static_cast<ptrdiff_t>((half + 400) * 2), samples.end());
	CHECK(AcRms(before) < 0.002);
	CHECK(Rms(after) > 0.05);
	for (float sample : samples)
		CHECK(std::abs(sample) <= 1.0f);

	// The tone is about 440 Hz: count zero crossings of the left channel after the attack.
	size_t crossings = 0;
	for (size_t i = (half + 400) * 2 + 2; i < samples.size(); i += 2)
		crossings += (samples[i - 2] < 0.0f) != (samples[i] < 0.0f);
	double seconds = static_cast<double>(samples.size() / 2 - half - 401) / 48000.0;
	CHECK(crossings / 2.0 / seconds == doctest::Approx(440.0).epsilon(0.03));
}

TEST_CASE("PSG tones reach the output and volumes scale them")
{
	SoundSystem sound;
	Ref<AudioStreamBuffer> stream = CreateRef<AudioStreamBuffer>(48000 * 4);
	sound.SetOutput(stream);

	// Tone 0: period 254 (about 440 Hz), full volume.
	sound.WritePsg(0, 0x80 | 0x0E);
	sound.WritePsg(0, 0x0F);
	sound.WritePsg(0, 0x90);
	for (int frame = 0; frame < 10; frame++)
		sound.EndFrame(FrameClocks);
	double loud = Rms(Drain(stream), 4000);
	CHECK(loud > 0.05);

	sound.SetPsgVolume(0.25f);
	for (int frame = 0; frame < 10; frame++)
		sound.EndFrame(FrameClocks);
	double quiet = Rms(Drain(stream), 4000);
	CHECK(quiet == doctest::Approx(loud * 0.25).epsilon(0.1));
}

TEST_CASE("Status reads see the chips' state at the time of the read")
{
	SoundSystem sound;
	// Timer A with the shortest period overflows after 1 sample once enabled.
	sound.WriteYm(0, 0, 0x24);
	sound.WriteYm(0, 1, 0xFF);
	sound.WriteYm(0, 0, 0x25);
	sound.WriteYm(0, 1, 0x03);
	sound.WriteYm(0, 0, 0x27);
	sound.WriteYm(0, 1, 0x05);
	CHECK((sound.ReadYmStatus(0) & 0x01) == 0);
	CHECK((sound.ReadYmStatus(SoundSystem::YmMasterClocksPerSample * 4) & 0x01) == 0x01);

	// A time that goes backwards does not run the chips backwards.
	sound.WritePsg(100, 0x9F);
	sound.ResetYm(SoundSystem::YmMasterClocksPerSample * 5);
	CHECK((sound.ReadYmStatus(SoundSystem::YmMasterClocksPerSample * 5) & 0x03) == 0);
}
