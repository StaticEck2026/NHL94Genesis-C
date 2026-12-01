// The translation unit that instantiates miniaudio. The engine uses only its device layer
// (CoreAudio on macOS) and its decoders; mixing is done by AudioEngine.
#include "Slapshot/Audio/AudioClip.h"
#include "Slapshot/Audio/AudioDevice.h"

#if defined(__GNUC__)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wpedantic"
	#pragma GCC diagnostic ignored "-Wunused-function"
	#pragma GCC diagnostic ignored "-Wunused-parameter"
	#pragma GCC diagnostic ignored "-Wsign-compare"
	#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
	#pragma GCC diagnostic ignored "-Wunused-variable"
	#pragma GCC diagnostic ignored "-Wcast-qual"
	#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#define MA_API static
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#if defined(__GNUC__)
	#pragma GCC diagnostic pop
#endif

#include <cmath>

namespace Slapshot {

	namespace {

		class MiniaudioDevice : public AudioDevice
		{
		public:
			MiniaudioDevice(RenderCallback callback)
				: m_Callback(std::move(callback))
			{
			}

			~MiniaudioDevice() override
			{
				if (m_DeviceInitialized)
					ma_device_uninit(&m_Device);
				if (m_ContextInitialized)
					ma_context_uninit(&m_Context);
			}

			bool Open(AudioBackend backend, uint32_t sampleRate, uint32_t channels)
			{
				const ma_backend nullBackends[] = { ma_backend_null };
				ma_result result = backend == AudioBackend::Null
					? ma_context_init(nullBackends, 1, nullptr, &m_Context)
					: ma_context_init(nullptr, 0, nullptr, &m_Context);
				if (result != MA_SUCCESS)
				{
					SS_CORE_ERROR("Audio context initialization failed: {}", ma_result_description(result));
					return false;
				}
				m_ContextInitialized = true;

				ma_device_config config = ma_device_config_init(ma_device_type_playback);
				config.playback.format = ma_format_f32;
				config.playback.channels = channels;
				config.sampleRate = sampleRate;
				config.dataCallback = &MiniaudioDevice::OnData;
				config.pUserData = this;
				// About 10 ms per period keeps latency low without starving the callback.
				config.periodSizeInMilliseconds = 10;

				result = ma_device_init(&m_Context, &config, &m_Device);
				if (result != MA_SUCCESS)
				{
					SS_CORE_ERROR("Audio device initialization failed: {}", ma_result_description(result));
					return false;
				}
				m_DeviceInitialized = true;

				result = ma_device_start(&m_Device);
				if (result != MA_SUCCESS)
				{
					SS_CORE_ERROR("Audio device failed to start: {}", ma_result_description(result));
					return false;
				}
				return true;
			}
		private:
			static void OnData(ma_device* device, void* output, const void* input, ma_uint32 frameCount)
			{
				(void)input;
				auto* self = static_cast<MiniaudioDevice*>(device->pUserData);
				self->m_Callback(static_cast<float*>(output), frameCount);
			}
		private:
			RenderCallback m_Callback;
			ma_context m_Context{};
			ma_device m_Device{};
			bool m_ContextInitialized = false;
			bool m_DeviceInitialized = false;
		};

	}

	Scope<AudioDevice> AudioDevice::Create(AudioBackend backend, uint32_t sampleRate, uint32_t channels, RenderCallback callback)
	{
		if (backend == AudioBackend::None || !callback)
			return nullptr;

		auto device = CreateScope<MiniaudioDevice>(std::move(callback));
		if (!device->Open(backend, sampleRate, channels))
			return nullptr;
		return device;
	}

	AudioClip::AudioClip(std::vector<float> samples)
		: m_Samples(std::move(samples))
	{
		// Interleaved stereo: drop a dangling half frame.
		if (m_Samples.size() % 2 != 0)
			m_Samples.pop_back();
	}

	float AudioClip::GetDurationSeconds() const
	{
		return static_cast<float>(GetFrameCount()) / static_cast<float>(AudioEngine::SampleRate);
	}

	Ref<AudioClip> AudioClip::LoadFromFile(const std::filesystem::path& path)
	{
		// The decoder converts to the mixer format (float, stereo, 48 kHz) while reading.
		ma_decoder_config config = ma_decoder_config_init(ma_format_f32, AudioEngine::Channels, AudioEngine::SampleRate);
		ma_decoder decoder;
		ma_result result = ma_decoder_init_file(path.string().c_str(), &config, &decoder);
		if (result != MA_SUCCESS)
		{
			SS_CORE_ERROR("Could not decode audio file '{}': {}", path.string(), ma_result_description(result));
			return nullptr;
		}

		const uint64_t maxFrames = static_cast<uint64_t>(MaxSeconds) * AudioEngine::SampleRate;
		std::vector<float> samples;
		std::vector<float> chunk(4096 * AudioEngine::Channels);
		bool truncated = false;
		for (;;)
		{
			ma_uint64 framesRead = 0;
			result = ma_decoder_read_pcm_frames(&decoder, chunk.data(), 4096, &framesRead);
			if (framesRead > 0)
				samples.insert(samples.end(), chunk.begin(), chunk.begin() + static_cast<ptrdiff_t>(framesRead * AudioEngine::Channels));
			if (result != MA_SUCCESS || framesRead == 0)
				break;
			if (samples.size() / AudioEngine::Channels >= maxFrames)
			{
				truncated = true;
				break;
			}
		}
		ma_decoder_uninit(&decoder);

		if (truncated)
			SS_CORE_WARN("Audio file '{}' is longer than {} seconds and was truncated", path.string(), MaxSeconds);
		if (samples.empty())
		{
			SS_CORE_ERROR("Audio file '{}' contains no audio", path.string());
			return nullptr;
		}
		return CreateRef<AudioClip>(std::move(samples));
	}

	Ref<AudioClip> AudioClip::CreateFromPCM(std::span<const float> interleaved, uint32_t channels, uint32_t sampleRate)
	{
		if ((channels != 1 && channels != 2) || sampleRate == 0 || interleaved.size() < channels)
			return nullptr;

		size_t inputFrames = interleaved.size() / channels;
		double ratio = static_cast<double>(AudioEngine::SampleRate) / static_cast<double>(sampleRate);
		size_t outputFrames = static_cast<size_t>(std::llround(static_cast<double>(inputFrames) * ratio));
		if (outputFrames == 0 || outputFrames > static_cast<size_t>(MaxSeconds) * AudioEngine::SampleRate)
			return nullptr;

		auto fetch = [&](size_t frame, uint32_t channel)
		{
			frame = std::min(frame, inputFrames - 1);
			return channels == 1 ? interleaved[frame] : interleaved[frame * 2 + channel];
		};

		// Linear interpolation: adequate for effects authored at arbitrary rates. Clips that need
		// better conversion should be stored at 48 kHz.
		std::vector<float> samples(outputFrames * 2);
		for (size_t frame = 0; frame < outputFrames; frame++)
		{
			double position = static_cast<double>(frame) / ratio;
			size_t index = static_cast<size_t>(position);
			float fraction = static_cast<float>(position - static_cast<double>(index));
			for (uint32_t channel = 0; channel < 2; channel++)
				samples[frame * 2 + channel] = fetch(index, channel) * (1.0f - fraction) + fetch(index + 1, channel) * fraction;
		}
		return CreateRef<AudioClip>(std::move(samples));
	}

}
