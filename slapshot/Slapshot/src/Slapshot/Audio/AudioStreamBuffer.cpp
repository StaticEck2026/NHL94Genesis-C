#include "Slapshot/Audio/AudioStreamBuffer.h"

#include <algorithm>
#include <cstring>

namespace Slapshot {

	AudioStreamBuffer::AudioStreamBuffer(uint32_t capacityFrames)
		: m_Capacity(std::max(capacityFrames, 1u)), m_Data((static_cast<size_t>(m_Capacity) + 1) * 2, 0.0f)
	{
	}

	uint32_t AudioStreamBuffer::GetAvailable() const
	{
		uint32_t read = m_ReadIndex.load(std::memory_order_acquire);
		uint32_t write = m_WriteIndex.load(std::memory_order_acquire);
		uint32_t slots = m_Capacity + 1;
		return (write + slots - read) % slots;
	}

	uint32_t AudioStreamBuffer::Write(const float* interleavedStereo, uint32_t frames)
	{
		uint32_t slots = m_Capacity + 1;
		uint32_t read = m_ReadIndex.load(std::memory_order_acquire);
		uint32_t write = m_WriteIndex.load(std::memory_order_relaxed);
		uint32_t free = m_Capacity - (write + slots - read) % slots;

		uint32_t count = std::min(frames, free);
		for (uint32_t i = 0; i < count; i++)
		{
			m_Data[static_cast<size_t>(write) * 2] = interleavedStereo[static_cast<size_t>(i) * 2];
			m_Data[static_cast<size_t>(write) * 2 + 1] = interleavedStereo[static_cast<size_t>(i) * 2 + 1];
			write = (write + 1) % slots;
		}
		m_WriteIndex.store(write, std::memory_order_release);

		if (count < frames)
			m_OverrunFrames.fetch_add(frames - count, std::memory_order_relaxed);
		return count;
	}

	uint32_t AudioStreamBuffer::Read(float* interleavedStereo, uint32_t frames)
	{
		uint32_t slots = m_Capacity + 1;
		uint32_t write = m_WriteIndex.load(std::memory_order_acquire);
		uint32_t read = m_ReadIndex.load(std::memory_order_relaxed);
		uint32_t available = (write + slots - read) % slots;

		uint32_t count = std::min(frames, available);
		for (uint32_t i = 0; i < count; i++)
		{
			interleavedStereo[static_cast<size_t>(i) * 2] = m_Data[static_cast<size_t>(read) * 2];
			interleavedStereo[static_cast<size_t>(i) * 2 + 1] = m_Data[static_cast<size_t>(read) * 2 + 1];
			read = (read + 1) % slots;
		}
		m_ReadIndex.store(read, std::memory_order_release);

		if (count < frames)
		{
			std::memset(interleavedStereo + static_cast<size_t>(count) * 2, 0, static_cast<size_t>(frames - count) * 2 * sizeof(float));
			m_UnderrunFrames.fetch_add(frames - count, std::memory_order_relaxed);
		}
		return count;
	}

	void AudioStreamBuffer::Clear()
	{
		m_ReadIndex.store(m_WriteIndex.load(std::memory_order_acquire), std::memory_order_release);
	}

}
