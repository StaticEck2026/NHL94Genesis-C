#pragma once

#include "Slapshot/Core/Base.h"

#include <filesystem>
#include <span>
#include <vector>

namespace Slapshot {

	// Fully decoded sound, stored in the mixer's format (48 kHz stereo float).
	class AudioClip
	{
	public:
		// Longest clip that will be decoded into memory.
		static constexpr uint32_t MaxSeconds = 600;

		// `samples` is interleaved stereo at AudioEngine::SampleRate.
		explicit AudioClip(std::vector<float> samples);

		// Decodes WAV, FLAC or MP3. Returns nullptr when the file cannot be read or decoded.
		[[nodiscard]] static Ref<AudioClip> LoadFromFile(const std::filesystem::path& path);
		// Builds a clip from PCM at any rate and channel count (1 or 2), converting to the mixer format.
		[[nodiscard]] static Ref<AudioClip> CreateFromPCM(std::span<const float> interleaved, uint32_t channels, uint32_t sampleRate);

		uint32_t GetFrameCount() const { return static_cast<uint32_t>(m_Samples.size() / 2); }
		float GetDurationSeconds() const;
		const std::vector<float>& GetSamples() const { return m_Samples; }
	private:
		std::vector<float> m_Samples;
	};

}
