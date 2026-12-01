#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

namespace Slapshot {

	// A single-producer, single-consumer ring of stereo float frames at the mixer's sample rate.
	// The game thread writes generated audio (the Mega Drive's sound chips, for example) and the
	// audio thread reads it. Neither side blocks.
	class AudioStreamBuffer
	{
	public:
		explicit AudioStreamBuffer(uint32_t capacityFrames);

		uint32_t GetCapacity() const { return m_Capacity; }
		// Frames currently queued.
		uint32_t GetAvailable() const;

		// Producer side. Returns the number of frames written; frames that do not fit are dropped.
		uint32_t Write(const float* interleavedStereo, uint32_t frames);
		// Consumer side. Fills `out` completely; frames that are not available are written as
		// silence. Returns the number of real frames read.
		uint32_t Read(float* interleavedStereo, uint32_t frames);
		// Consumer side: drops everything queued.
		void Clear();

		// Total frames of silence handed out because the producer fell behind.
		uint64_t GetUnderrunFrames() const { return m_UnderrunFrames.load(std::memory_order_relaxed); }
		// Total frames dropped because the consumer fell behind.
		uint64_t GetOverrunFrames() const { return m_OverrunFrames.load(std::memory_order_relaxed); }
	private:
		uint32_t m_Capacity;
		// One extra slot distinguishes full from empty.
		std::vector<float> m_Data;
		std::atomic<uint32_t> m_ReadIndex{ 0 };
		std::atomic<uint32_t> m_WriteIndex{ 0 };
		std::atomic<uint64_t> m_UnderrunFrames{ 0 };
		std::atomic<uint64_t> m_OverrunFrames{ 0 };
	};

}
