#pragma once

#include "Slapshot/Core/Log.h"

#include <cstdlib>
#include <filesystem>
#include <string>

namespace Slapshot::Internal {

	inline std::string FormatAssertion(const char* kind, const char* expression, const char* file, int line, const std::string& message = {})
	{
		std::string location = std::format("{}:{}", std::filesystem::path(file).filename().string(), line);
		if (message.empty())
			return std::format("{} '{}' failed at {}", kind, expression, location);
		return std::format("{} failed at {}: {}", kind, location, message);
	}

}

// Asserts are compiled in for Debug builds only and are for programmer errors. Bad external
// data (files, scripts, ROMs, agent commands) is never an assert: report it through a return value.
//   SS_CORE_ASSERT(pointer);
//   SS_CORE_ASSERT(index < count, "index {} out of range", index);
#define SS_INTERNAL_CHECK_IMPL(logger, kind, check, ...) \
	do \
	{ \
		if (!(check)) \
		{ \
			::Slapshot::Log::Write(::Slapshot::LogLevel::Critical, logger, \
				::Slapshot::Internal::FormatAssertion(kind, SS_STRINGIFY_MACRO(check), __FILE__, __LINE__ __VA_OPT__(, std::format(__VA_ARGS__)))); \
			SS_DEBUGBREAK(); \
			std::abort(); \
		} \
	} while (false)

#ifdef SS_ENABLE_ASSERTS
	#define SS_ASSERT(check, ...) SS_INTERNAL_CHECK_IMPL("APP", "Assertion", check __VA_OPT__(,) __VA_ARGS__)
	#define SS_CORE_ASSERT(check, ...) SS_INTERNAL_CHECK_IMPL("SLAPSHOT", "Assertion", check __VA_OPT__(,) __VA_ARGS__)
#else
	#define SS_ASSERT(...)
	#define SS_CORE_ASSERT(...)
#endif

// Like SS_CORE_ASSERT but active in every configuration; the expression is always evaluated.
#define SS_CORE_VERIFY(check, ...) SS_INTERNAL_CHECK_IMPL("SLAPSHOT", "Verify", check __VA_OPT__(,) __VA_ARGS__)
