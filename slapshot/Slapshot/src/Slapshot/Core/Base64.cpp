#include "Slapshot/Core/Base64.h"

namespace Slapshot {

	namespace {

		constexpr char c_Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

		int DecodeChar(char c)
		{
			if (c >= 'A' && c <= 'Z') return c - 'A';
			if (c >= 'a' && c <= 'z') return c - 'a' + 26;
			if (c >= '0' && c <= '9') return c - '0' + 52;
			if (c == '+') return 62;
			if (c == '/') return 63;
			return -1;
		}

	}

	std::string Base64::Encode(std::span<const uint8_t> data)
	{
		std::string out;
		out.reserve((data.size() + 2) / 3 * 4);
		size_t i = 0;
		for (; i + 3 <= data.size(); i += 3)
		{
			uint32_t triple = static_cast<uint32_t>(data[i]) << 16 | static_cast<uint32_t>(data[i + 1]) << 8 | data[i + 2];
			out += c_Alphabet[(triple >> 18) & 63];
			out += c_Alphabet[(triple >> 12) & 63];
			out += c_Alphabet[(triple >> 6) & 63];
			out += c_Alphabet[triple & 63];
		}
		size_t rest = data.size() - i;
		if (rest > 0)
		{
			uint32_t triple = static_cast<uint32_t>(data[i]) << 16 | (rest == 2 ? static_cast<uint32_t>(data[i + 1]) << 8 : 0u);
			out += c_Alphabet[(triple >> 18) & 63];
			out += c_Alphabet[(triple >> 12) & 63];
			out += rest == 2 ? c_Alphabet[(triple >> 6) & 63] : '=';
			out += '=';
		}
		return out;
	}

	std::optional<std::vector<uint8_t>> Base64::Decode(std::string_view text)
	{
		std::vector<uint8_t> out;
		uint32_t accumulator = 0;
		int bits = 0;
		size_t padding = 0;
		size_t symbols = 0;
		for (char c : text)
		{
			if (c == ' ' || c == '\n' || c == '\r' || c == '\t')
				continue;
			if (c == '=')
			{
				padding++;
				symbols++;
				continue;
			}
			// Data after padding is malformed.
			if (padding > 0)
				return std::nullopt;
			int value = DecodeChar(c);
			if (value < 0)
				return std::nullopt;
			symbols++;
			accumulator = (accumulator << 6) | static_cast<uint32_t>(value);
			bits += 6;
			if (bits >= 8)
			{
				bits -= 8;
				out.push_back(static_cast<uint8_t>(accumulator >> bits));
			}
		}
		if (symbols % 4 != 0 || padding > 2)
			return std::nullopt;
		return out;
	}

}
