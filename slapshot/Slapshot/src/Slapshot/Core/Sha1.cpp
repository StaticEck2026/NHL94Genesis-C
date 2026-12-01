#include "Slapshot/Core/Sha1.h"

#include <cstring>
#include <format>

namespace Slapshot {

	namespace {

		uint32_t RotateLeft(uint32_t value, int bits)
		{
			return (value << bits) | (value >> (32 - bits));
		}

	}

	Sha1::Sha1()
		: m_State{ 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 }
	{
	}

	void Sha1::ProcessBlock(const uint8_t* block)
	{
		uint32_t w[80];
		for (int i = 0; i < 16; i++)
			w[i] = static_cast<uint32_t>(block[i * 4]) << 24 | static_cast<uint32_t>(block[i * 4 + 1]) << 16 | static_cast<uint32_t>(block[i * 4 + 2]) << 8 | block[i * 4 + 3];
		for (int i = 16; i < 80; i++)
			w[i] = RotateLeft(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

		uint32_t a = m_State[0], b = m_State[1], c = m_State[2], d = m_State[3], e = m_State[4];
		for (int i = 0; i < 80; i++)
		{
			uint32_t f, k;
			if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
			else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
			else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
			else { f = b ^ c ^ d; k = 0xCA62C1D6; }
			uint32_t temp = RotateLeft(a, 5) + f + e + k + w[i];
			e = d;
			d = c;
			c = RotateLeft(b, 30);
			b = a;
			a = temp;
		}
		m_State[0] += a;
		m_State[1] += b;
		m_State[2] += c;
		m_State[3] += d;
		m_State[4] += e;
	}

	void Sha1::Update(std::span<const uint8_t> data)
	{
		for (uint8_t byte : data)
		{
			m_Buffer[m_BufferSize++] = byte;
			if (m_BufferSize == 64)
			{
				ProcessBlock(m_Buffer);
				m_BufferSize = 0;
			}
		}
		m_Length += data.size();
	}

	std::array<uint8_t, 20> Sha1::Finish()
	{
		uint64_t bitLength = m_Length * 8;
		uint8_t padding = 0x80;
		Update({ &padding, 1 });
		uint8_t zero = 0;
		while (m_BufferSize != 56)
			Update({ &zero, 1 });
		uint8_t length[8];
		for (int i = 0; i < 8; i++)
			length[i] = static_cast<uint8_t>(bitLength >> (56 - 8 * i));
		Update(length);

		std::array<uint8_t, 20> digest;
		for (int i = 0; i < 5; i++)
			for (int j = 0; j < 4; j++)
				digest[static_cast<size_t>(i * 4 + j)] = static_cast<uint8_t>(m_State[i] >> (24 - 8 * j));
		return digest;
	}

	std::string Sha1::HexDigest(std::span<const uint8_t> data)
	{
		Sha1 sha;
		sha.Update(data);
		std::string text;
		for (uint8_t byte : sha.Finish())
			text += std::format("{:02x}", byte);
		return text;
	}

}
