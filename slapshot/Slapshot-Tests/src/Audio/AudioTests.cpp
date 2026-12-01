#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Audio/AudioStreamBuffer.h"
#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scene/Scene.h"

#include <cmath>
#include <cstring>
#include <thread>

using namespace Slapshot;
using namespace Slapshot::Tests;

namespace {

	Ref<AudioClip> ConstantClip(float left, float right, uint32_t frames)
	{
		std::vector<float> samples(static_cast<size_t>(frames) * 2);
		for (uint32_t i = 0; i < frames; i++)
		{
			samples[i * 2] = left;
			samples[i * 2 + 1] = right;
		}
		return CreateRef<AudioClip>(std::move(samples));
	}

	// Writes a 16-bit PCM WAV file.
	void WriteWav(const std::filesystem::path& path, uint32_t sampleRate, uint16_t channels, const std::vector<int16_t>& samples)
	{
		std::vector<uint8_t> data;
		auto put32 = [&](uint32_t v) { for (int i = 0; i < 4; i++) data.push_back(static_cast<uint8_t>(v >> (8 * i))); };
		auto put16 = [&](uint16_t v) { data.push_back(static_cast<uint8_t>(v)); data.push_back(static_cast<uint8_t>(v >> 8)); };
		uint32_t bytes = static_cast<uint32_t>(samples.size() * 2);
		data.insert(data.end(), { 'R', 'I', 'F', 'F' }); put32(36 + bytes);
		data.insert(data.end(), { 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ' }); put32(16);
		put16(1); put16(channels); put32(sampleRate); put32(sampleRate * channels * 2); put16(static_cast<uint16_t>(channels * 2)); put16(16);
		data.insert(data.end(), { 'd', 'a', 't', 'a' }); put32(bytes);
		for (int16_t sample : samples)
			put16(static_cast<uint16_t>(sample));
		REQUIRE(FileSystem::WriteBinary(path, data));
	}

	std::vector<float> Mix(uint32_t frames)
	{
		std::vector<float> output(static_cast<size_t>(frames) * 2);
		AudioEngine::Mix(output.data(), frames);
		return output;
	}

	class AudioFixture
	{
	public:
		AudioFixture() { AudioEngine::Init(AudioBackend::None); }
		~AudioFixture() { AudioEngine::Shutdown(); }
	};

}

TEST_CASE("Voices play a clip once, then free themselves")
{
	AudioFixture audio;
	uint32_t voice = AudioEngine::Play(ConstantClip(0.25f, 0.5f, 100));
	REQUIRE(voice != 0);
	CHECK(AudioEngine::IsPlaying(voice));
	CHECK(AudioEngine::GetActiveVoiceCount() == 1);

	std::vector<float> output = Mix(150);
	CHECK(output[0] == doctest::Approx(0.25f));
	CHECK(output[1] == doctest::Approx(0.5f));
	CHECK(output[99 * 2] == doctest::Approx(0.25f));
	CHECK(output[100 * 2] == 0.0f);
	CHECK_FALSE(AudioEngine::IsPlaying(voice));
	CHECK(AudioEngine::GetActiveVoiceCount() == 0);
}

TEST_CASE("Looping voices wrap; volume, pan, master volume and clamping apply")
{
	AudioFixture audio;
	uint32_t voice = AudioEngine::Play(ConstantClip(0.5f, 0.5f, 10), 1.0f, 0.0f, true);
	std::vector<float> output = Mix(35);
	CHECK(output[34 * 2] == doctest::Approx(0.5f));
	CHECK(AudioEngine::IsPlaying(voice));

	AudioEngine::SetVoiceVolume(voice, 0.5f);
	CHECK(Mix(1)[0] == doctest::Approx(0.25f));

	AudioEngine::SetVoiceVolume(voice, 1.0f);
	AudioEngine::SetVoicePan(voice, 1.0f);
	output = Mix(1);
	CHECK(output[0] == doctest::Approx(0.0f).epsilon(0.001));
	CHECK(output[1] == doctest::Approx(0.5f));

	AudioEngine::SetVoicePan(voice, 0.0f);
	AudioEngine::SetMasterVolume(0.5f);
	CHECK(Mix(1)[0] == doctest::Approx(0.25f));
	AudioEngine::SetMasterVolume(10.0f);
	CHECK(Mix(1)[0] == 1.0f);
	AudioEngine::SetMasterVolume(1.0f);

	AudioEngine::Stop(voice);
	CHECK(Mix(1)[0] == 0.0f);
}

TEST_CASE("Voices are limited and bad requests are refused")
{
	AudioFixture audio;
	QuietLog quiet;
	Ref<AudioClip> clip = ConstantClip(0.0f, 0.0f, 10);
	for (uint32_t i = 0; i < AudioEngine::MaxVoices; i++)
		CHECK(AudioEngine::Play(clip, 1.0f, 0.0f, true) != 0);
	CHECK(AudioEngine::Play(clip) == 0);
	CHECK(AudioEngine::Play(nullptr) == 0);
	AudioEngine::StopAll();
	CHECK(AudioEngine::GetActiveVoiceCount() == 0);
	CHECK(AudioEngine::Play(CreateRef<AudioClip>(std::vector<float>{})) == 0);
}

TEST_CASE("Streams are mixed with their volume and run silent when starved")
{
	AudioFixture audio;
	Ref<AudioStreamBuffer> stream = CreateRef<AudioStreamBuffer>(64);
	AudioEngine::AddStream(stream, 0.5f);

	std::vector<float> input(20, 0.8f);
	CHECK(stream->Write(input.data(), 10) == 10);
	std::vector<float> output = Mix(12);
	CHECK(output[0] == doctest::Approx(0.4f));
	CHECK(output[9 * 2] == doctest::Approx(0.4f));
	CHECK(output[10 * 2] == 0.0f);
	CHECK(stream->GetUnderrunFrames() == 2);

	AudioEngine::SetStreamVolume(stream, 1.0f);
	stream->Write(input.data(), 1);
	CHECK(Mix(1)[0] == doctest::Approx(0.8f));

	AudioEngine::RemoveStream(stream);
	stream->Write(input.data(), 1);
	CHECK(Mix(1)[0] == 0.0f);
}

TEST_CASE("The stream ring buffer keeps order, reports overruns and survives concurrent use")
{
	AudioStreamBuffer buffer(4);
	float frames[12] = { 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6 };
	CHECK(buffer.Write(frames, 6) == 4);
	CHECK(buffer.GetOverrunFrames() == 2);
	CHECK(buffer.GetAvailable() == 4);

	float out[4];
	CHECK(buffer.Read(out, 2) == 2);
	CHECK(out[0] == 1.0f);
	CHECK(out[2] == 2.0f);
	CHECK(buffer.Write(frames + 8, 2) == 2);
	float rest[8];
	CHECK(buffer.Read(rest, 4) == 4);
	CHECK(rest[0] == 3.0f);
	CHECK(rest[6] == 6.0f);
	buffer.Write(frames, 2);
	buffer.Clear();
	CHECK(buffer.GetAvailable() == 0);

	// One producer, one consumer: every frame arrives once, in order.
	AudioStreamBuffer shared(256);
	constexpr int total = 200000;
	std::thread producer([&]
	{
		int next = 0;
		while (next < total)
		{
			float frame[2] = { static_cast<float>(next), static_cast<float>(next) };
			if (shared.Write(frame, 1) == 1)
				next++;
		}
	});
	int expected = 0;
	bool ordered = true;
	while (expected < total)
	{
		if (shared.GetAvailable() == 0)
			continue;
		float frame[2];
		shared.Read(frame, 1);
		ordered &= frame[0] == static_cast<float>(expected);
		expected++;
	}
	producer.join();
	CHECK(ordered);
}

TEST_CASE("Audio clips decode WAV files and convert to the mixer format")
{
	TempDirectory directory;
	QuietLog quiet;

	// 24 kHz mono: doubled in length, duplicated to both channels.
	std::vector<int16_t> samples(2400, 16384);
	WriteWav(directory / "mono.wav", 24000, 1, samples);
	Ref<AudioClip> clip = AudioClip::LoadFromFile(directory / "mono.wav");
	REQUIRE(clip);
	CHECK(clip->GetFrameCount() == doctest::Approx(4800).epsilon(0.01));
	CHECK(clip->GetDurationSeconds() == doctest::Approx(0.1f).epsilon(0.01));
	CHECK(clip->GetSamples()[2000] == doctest::Approx(0.5f).epsilon(0.01));
	CHECK(clip->GetSamples()[2001] == doctest::Approx(0.5f).epsilon(0.01));

	directory.Write("garbage.wav", "not a wav file at all");
	CHECK(AudioClip::LoadFromFile(directory / "garbage.wav") == nullptr);
	CHECK(AudioClip::LoadFromFile(directory / "missing.wav") == nullptr);

	std::vector<float> stereo = { 0.0f, 1.0f, 0.5f, -1.0f };
	Ref<AudioClip> converted = AudioClip::CreateFromPCM(stereo, 2, 24000);
	REQUIRE(converted);
	CHECK(converted->GetFrameCount() == 4);
	CHECK(AudioClip::CreateFromPCM(stereo, 3, 24000) == nullptr);
	CHECK(AudioClip::CreateFromPCM(stereo, 2, 0) == nullptr);
	CHECK(AudioClip::CreateFromPCM({}, 1, 48000) == nullptr);
}

TEST_CASE("The null output device pulls audio from the mixer in real time")
{
	REQUIRE(AudioEngine::Init(AudioBackend::Null));
	CHECK(AudioEngine::GetBackend() == AudioBackend::Null);

	Ref<AudioStreamBuffer> stream = CreateRef<AudioStreamBuffer>(48000);
	std::vector<float> second(96000, 0.1f);
	stream->Write(second.data(), 48000);
	AudioEngine::AddStream(stream);

	// The device consumes about 48000 frames per second.
	for (int i = 0; i < 100 && stream->GetAvailable() > 40000; i++)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	CHECK(stream->GetAvailable() <= 40000);

	AudioEngine::Shutdown();
	CHECK_FALSE(AudioEngine::IsInitialized());
	// Calls after shutdown are harmless.
	CHECK(AudioEngine::Play(ConstantClip(0.1f, 0.1f, 10)) == 0);
	AudioEngine::StopAll();
}

TEST_CASE("Audio sources start with the scene and stop with it")
{
	EngineFixture engine;
	std::vector<int16_t> samples(48000, 1000);
	WriteWav(engine.Assets / "loop.wav", 48000, 1, samples);

	Scene scene;
	Entity entity = scene.CreateEntity("Speaker");
	auto& source = entity.AddComponent<AudioSourceComponent>();
	source.ClipPath = "loop.wav";
	source.Loop = true;
	Entity silent = scene.CreateEntity("Silent");
	silent.AddComponent<AudioSourceComponent>().ClipPath = "loop.wav";
	silent.GetComponent<AudioSourceComponent>().PlayOnStart = false;

	scene.OnRuntimeStart();
	uint32_t voice = entity.GetComponent<AudioSourceComponent>().Voice;
	CHECK(voice != 0);
	CHECK(AudioEngine::IsPlaying(voice));
	CHECK(silent.GetComponent<AudioSourceComponent>().Voice == 0);
	CHECK(Mix(4)[0] > 0.0f);

	scene.OnRuntimeStop();
	CHECK_FALSE(AudioEngine::IsPlaying(voice));
	CHECK(entity.GetComponent<AudioSourceComponent>().Voice == 0);
}
