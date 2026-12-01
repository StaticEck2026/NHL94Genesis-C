#pragma once

#include "Slapshot/Core/PlatformDetection.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#ifdef SS_DEBUG
	#if defined(SS_PLATFORM_MACOS) || defined(SS_PLATFORM_LINUX)
		#include <signal.h>
		#define SS_DEBUGBREAK() raise(SIGTRAP)
	#endif
	#define SS_ENABLE_ASSERTS
#else
	#define SS_DEBUGBREAK()
#endif

#define SS_EXPAND_MACRO(x) x
#define SS_STRINGIFY_MACRO(x) #x

#define BIT(x) (1u << (x))

#define SS_BIND_EVENT_FN(fn) [this](auto&&... args) -> decltype(auto) { return this->fn(std::forward<decltype(args)>(args)...); }

namespace Slapshot {

	template<typename T>
	using Scope = std::unique_ptr<T>;
	template<typename T, typename... Args>
	constexpr Scope<T> CreateScope(Args&&... args)
	{
		return std::make_unique<T>(std::forward<Args>(args)...);
	}

	template<typename T>
	using Ref = std::shared_ptr<T>;
	template<typename T, typename... Args>
	constexpr Ref<T> CreateRef(Args&&... args)
	{
		return std::make_shared<T>(std::forward<Args>(args)...);
	}

}

#include "Slapshot/Core/Log.h"
#include "Slapshot/Core/Assert.h"
