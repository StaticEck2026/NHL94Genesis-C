#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace Slapshot {

	// SHA-1, used to identify ROM dumps (not for security).
	class Sha1
	{
	public:
		Sha1();

		void Update(std::span<const uint8_t> data);
		std::array<uint8_t, 20> Finish();

		// Lower-case hexadecimal digest of `data`.
		static std::string HexDigest(std::span<const uint8_t> data);
	private:
		void ProcessBlock(const uint8_t* block);
	private:
		uint32_t m_State[5];
		uint8_t m_Buffer[64];
		uint64_t m_Length = 0;
		uint32_t m_BufferSize = 0;
	};

}
