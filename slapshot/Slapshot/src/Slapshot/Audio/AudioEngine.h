#pragma once

#include "Slapshot/Audio/AudioClip.h"
#include "Slapshot/Audio/AudioStreamBuffer.h"
#include "Slapshot/Core/Base.h"

namespace Slapshot {

	enum class AudioBackend : uint8_t
	{
		// No output device. Mix() is called by whoever wants the audio (tests, offline capture).
		None = 0,
		// A device that discards audio but runs in real time; exercises the device code path anywhere.
		Null,
		// The operating system's default output (CoreAudio on macOS).
		Default
	};

	// The engine's mixer: plays clips as voices and mixes continuous streams, producing 48 kHz
	// stereo float for the output device.
	class AudioEngine
	{
	public:
		static constexpr uint32_t SampleRate = 48000;
		static constexpr uint32_t Channels = 2;
		static constexpr uint32_t MaxVoices = 64;

		// Returns false when the requested device could not be opened; the engine then keeps
		// working without a device (as if AudioBackend::None had been requested).
		static bool Init(AudioBackend backend);
		static void Shutdown();
		static bool IsInitialized();
		static AudioBackend GetBackend();

		// Starts playing a clip. Returns a voice handle, or 0 when the clip is null or all voices are busy.
		static uint32_t Play(const Ref<AudioClip>& clip, float volume = 1.0f, float pan = 0.0f, bool loop = false);
		static void Stop(uint32_t voice);
		static void StopAll();
		static bool IsPlaying(uint32_t voice);
		static void SetVoiceVolume(uint32_t voice, float volume);
		static void SetVoicePan(uint32_t voice, float pan);
		static uint32_t GetActiveVoiceCount();

		// Streams are mixed for as long as they stay registered.
		static void AddStream(const Ref<AudioStreamBuffer>& stream, float volume = 1.0f);
		static void RemoveStream(const Ref<AudioStreamBuffer>& stream);
		static void SetStreamVolume(const Ref<AudioStreamBuffer>& stream, float volume);

		static float GetMasterVolume();
		static void SetMasterVolume(float volume);

		// Renders the next `frames` frames of interleaved stereo into `output`. Called by the
		// output device; with AudioBackend::None the caller drives it. Output is clamped to [-1, 1].
		static void Mix(float* output, uint32_t frames);
	};

}
