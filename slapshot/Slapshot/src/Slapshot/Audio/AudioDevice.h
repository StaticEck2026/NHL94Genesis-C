#pragma once

#include "Slapshot/Audio/AudioEngine.h"

#include <functional>

namespace Slapshot {

	// An open, running audio output. The callback is invoked on the device's audio thread and
	// must fill `frames` interleaved frames.
	class AudioDevice
	{
	public:
		using RenderCallback = std::function<void(float* output, uint32_t frames)>;

		virtual ~AudioDevice() = default;

		// Returns nullptr when the device cannot be opened or started.
		static Scope<AudioDevice> Create(AudioBackend backend, uint32_t sampleRate, uint32_t channels, RenderCallback callback);
	};

}
