#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>

namespace Slapshot {

	// A non-negative integer in JSON, whichever way it is stored: values parsed from text are
	// unsigned, values built in code or converted from Lua may be signed.
	inline std::optional<uint64_t> GetNonNegativeInteger(const nlohmann::json& value)
	{
		if (value.is_number_unsigned())
			return value.get<uint64_t>();
		if (value.is_number_integer() && value.get<int64_t>() >= 0)
			return static_cast<uint64_t>(value.get<int64_t>());
		return std::nullopt;
	}

}
