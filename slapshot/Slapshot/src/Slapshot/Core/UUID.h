#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace Slapshot {

	// 64-bit random identifier for entities and assets. Zero is never generated and means "none".
	class UUID
	{
	public:
		UUID();
		constexpr UUID(uint64_t uuid)
			: m_UUID(uuid)
		{
		}

		constexpr operator uint64_t() const { return m_UUID; }
	private:
		uint64_t m_UUID;
	};

}

namespace std {

	template<>
	struct hash<Slapshot::UUID>
	{
		size_t operator()(const Slapshot::UUID& uuid) const noexcept
		{
			return hash<uint64_t>()(static_cast<uint64_t>(uuid));
		}
	};

}
