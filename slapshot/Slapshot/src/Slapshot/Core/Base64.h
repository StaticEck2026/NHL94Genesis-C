#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Slapshot {

	// Standard Base64 (RFC 4648, with padding).
	class Base64
	{
	public:
		static std::string Encode(std::span<const uint8_t> data);
		// Returns nullopt for text that is not valid Base64. Whitespace is ignored.
		static std::optional<std::vector<uint8_t>> Decode(std::string_view text);
	};

}
