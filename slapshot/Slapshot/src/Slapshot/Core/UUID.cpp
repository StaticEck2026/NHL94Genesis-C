#include "Slapshot/Core/UUID.h"

#include <mutex>
#include <random>

namespace Slapshot {

	namespace {

		uint64_t GenerateUUID()
		{
			static std::mutex s_Mutex;
			static std::mt19937_64 s_Engine{ std::random_device{}() };
			static std::uniform_int_distribution<uint64_t> s_Distribution(1, UINT64_MAX);

			std::scoped_lock lock(s_Mutex);
			return s_Distribution(s_Engine);
		}

	}

	UUID::UUID()
		: m_UUID(GenerateUUID())
	{
	}

}
