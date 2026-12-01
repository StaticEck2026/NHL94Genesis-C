#include "Slapshot/Audio/AudioEngine.h"

#include "Slapshot/Audio/AudioDevice.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <vector>

namespace Slapshot {

	namespace {

		struct Voice
		{
			uint32_t Handle = 0;
			Ref<AudioClip> Clip;
			uint32_t Position = 0;
			float Volume = 1.0f;
			float Pan = 0.0f;
			bool Loop = false;
		};

		struct Stream
		{
			Ref<AudioStreamBuffer> Buffer;
			float Volume = 1.0f;
		};

		struct AudioEngineData
		{
			std::mutex Mutex;
			std::array<Voice, AudioEngine::MaxVoices> Voices;
			std::vector<Stream> Streams;
			std::vector<float> Scratch;
			uint32_t NextHandle = 1;
			float MasterVolume = 1.0f;
			AudioBackend Backend = AudioBackend::None;
			Scope<AudioDevice> Device;
		};

		Scope<AudioEngineData> s_Data;

		Voice* FindVoice(uint32_t handle)
		{
			if (handle == 0)
				return nullptr;
			for (Voice& voice : s_Data->Voices)
			{
				if (voice.Handle == handle)
					return &voice;
			}
			return nullptr;
		}

		// Constant-power pan: centre keeps both channels at unity.
		void GetPanGains(float pan, float& left, float& right)
		{
			pan = std::clamp(pan, -1.0f, 1.0f);
			left = pan <= 0.0f ? 1.0f : std::cos(pan * 1.57079632679f);
			right = pan >= 0.0f ? 1.0f : std::cos(-pan * 1.57079632679f);
		}

	}

	bool AudioEngine::Init(AudioBackend backend)
	{
		SS_CORE_ASSERT(!s_Data, "AudioEngine is already initialized");
		s_Data = CreateScope<AudioEngineData>();
		s_Data->Backend = AudioBackend::None;

		if (backend == AudioBackend::None)
			return true;

		s_Data->Device = AudioDevice::Create(backend, SampleRate, Channels, [](float* output, uint32_t frames) { AudioEngine::Mix(output, frames); });
		if (!s_Data->Device)
		{
			SS_CORE_WARN("No audio output device could be opened; continuing without sound");
			return false;
		}

		s_Data->Backend = backend;
		return true;
	}

	void AudioEngine::Shutdown()
	{
		if (!s_Data)
			return;
		// Stop the device first so its callback can no longer run.
		s_Data->Device.reset();
		s_Data.reset();
	}

	bool AudioEngine::IsInitialized()
	{
		return s_Data != nullptr;
	}

	AudioBackend AudioEngine::GetBackend()
	{
		return s_Data ? s_Data->Backend : AudioBackend::None;
	}

	uint32_t AudioEngine::Play(const Ref<AudioClip>& clip, float volume, float pan, bool loop)
	{
		if (!s_Data || !clip || clip->GetFrameCount() == 0)
			return 0;

		std::scoped_lock lock(s_Data->Mutex);
		for (Voice& voice : s_Data->Voices)
		{
			if (voice.Handle != 0)
				continue;

			voice.Handle = s_Data->NextHandle++;
			if (s_Data->NextHandle == 0)
				s_Data->NextHandle = 1;
			voice.Clip = clip;
			voice.Position = 0;
			voice.Volume = volume;
			voice.Pan = pan;
			voice.Loop = loop;
			return voice.Handle;
		}

		SS_CORE_WARN("All {} audio voices are in use; sound not played", MaxVoices);
		return 0;
	}

	void AudioEngine::Stop(uint32_t handle)
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		if (Voice* voice = FindVoice(handle))
			*voice = Voice{};
	}

	void AudioEngine::StopAll()
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		for (Voice& voice : s_Data->Voices)
			voice = Voice{};
	}

	bool AudioEngine::IsPlaying(uint32_t handle)
	{
		if (!s_Data)
			return false;
		std::scoped_lock lock(s_Data->Mutex);
		return FindVoice(handle) != nullptr;
	}

	void AudioEngine::SetVoiceVolume(uint32_t handle, float volume)
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		if (Voice* voice = FindVoice(handle))
			voice->Volume = volume;
	}

	void AudioEngine::SetVoicePan(uint32_t handle, float pan)
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		if (Voice* voice = FindVoice(handle))
			voice->Pan = pan;
	}

	uint32_t AudioEngine::GetActiveVoiceCount()
	{
		if (!s_Data)
			return 0;
		std::scoped_lock lock(s_Data->Mutex);
		uint32_t count = 0;
		for (const Voice& voice : s_Data->Voices)
			count += voice.Handle != 0;
		return count;
	}

	void AudioEngine::AddStream(const Ref<AudioStreamBuffer>& stream, float volume)
	{
		if (!s_Data || !stream)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		for (Stream& existing : s_Data->Streams)
		{
			if (existing.Buffer == stream)
			{
				existing.Volume = volume;
				return;
			}
		}
		s_Data->Streams.push_back({ stream, volume });
	}

	void AudioEngine::RemoveStream(const Ref<AudioStreamBuffer>& stream)
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		std::erase_if(s_Data->Streams, [&](const Stream& existing) { return existing.Buffer == stream; });
	}

	void AudioEngine::SetStreamVolume(const Ref<AudioStreamBuffer>& stream, float volume)
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		for (Stream& existing : s_Data->Streams)
		{
			if (existing.Buffer == stream)
				existing.Volume = volume;
		}
	}

	float AudioEngine::GetMasterVolume()
	{
		if (!s_Data)
			return 1.0f;
		std::scoped_lock lock(s_Data->Mutex);
		return s_Data->MasterVolume;
	}

	void AudioEngine::SetMasterVolume(float volume)
	{
		if (!s_Data)
			return;
		std::scoped_lock lock(s_Data->Mutex);
		s_Data->MasterVolume = std::max(volume, 0.0f);
	}

	void AudioEngine::Mix(float* output, uint32_t frames)
	{
		std::fill(output, output + static_cast<size_t>(frames) * Channels, 0.0f);
		if (!s_Data)
			return;

		std::scoped_lock lock(s_Data->Mutex);

		for (Voice& voice : s_Data->Voices)
		{
			if (voice.Handle == 0)
				continue;

			float leftGain, rightGain;
			GetPanGains(voice.Pan, leftGain, rightGain);
			leftGain *= voice.Volume;
			rightGain *= voice.Volume;

			const std::vector<float>& samples = voice.Clip->GetSamples();
			uint32_t clipFrames = voice.Clip->GetFrameCount();
			for (uint32_t frame = 0; frame < frames; frame++)
			{
				if (voice.Position >= clipFrames)
				{
					if (!voice.Loop)
						break;
					voice.Position = 0;
				}
				output[static_cast<size_t>(frame) * 2] += samples[static_cast<size_t>(voice.Position) * 2] * leftGain;
				output[static_cast<size_t>(frame) * 2 + 1] += samples[static_cast<size_t>(voice.Position) * 2 + 1] * rightGain;
				voice.Position++;
			}

			if (voice.Position >= clipFrames && !voice.Loop)
				voice = Voice{};
		}

		if (!s_Data->Streams.empty())
		{
			s_Data->Scratch.resize(static_cast<size_t>(frames) * Channels);
			for (Stream& stream : s_Data->Streams)
			{
				stream.Buffer->Read(s_Data->Scratch.data(), frames);
				for (size_t i = 0; i < s_Data->Scratch.size(); i++)
					output[i] += s_Data->Scratch[i] * stream.Volume;
			}
		}

		for (size_t i = 0; i < static_cast<size_t>(frames) * Channels; i++)
			output[i] = std::clamp(output[i] * s_Data->MasterVolume, -1.0f, 1.0f);
	}

}
