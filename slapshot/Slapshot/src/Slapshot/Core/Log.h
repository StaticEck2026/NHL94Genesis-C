#pragma once

#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>

namespace Slapshot {

	enum class LogLevel : uint8_t
	{
		Trace = 0, Info, Warn, Error, Critical, Off
	};

	struct LogMessage
	{
		LogLevel Level = LogLevel::Info;
		std::string_view Logger;
		std::string_view Text;
	};

	// Minimal thread-safe logger with two named channels (engine core and client).
	// Sinks receive every message at or above the active level.
	class Log
	{
	public:
		using Sink = std::function<void(const LogMessage&)>;

		static void Init();
		static void Shutdown();

		static void SetLevel(LogLevel level);
		static LogLevel GetLevel();

		// Returns an id that can be passed to RemoveSink.
		static uint32_t AddSink(Sink sink);
		static void RemoveSink(uint32_t id);

		// When disabled, nothing is written to stderr (sinks still receive messages).
		static void SetConsoleEnabled(bool enabled);
		static bool IsConsoleEnabled();

		static void Write(LogLevel level, std::string_view logger, std::string_view text);

		template<typename... Args>
		static void Print(LogLevel level, std::string_view logger, std::format_string<Args...> format, Args&&... args)
		{
			if (level < GetLevel())
				return;
			Write(level, logger, std::format(format, std::forward<Args>(args)...));
		}

		static const char* LevelToString(LogLevel level);
	};

}

// Core log macros
#define SS_CORE_TRACE(...)    ::Slapshot::Log::Print(::Slapshot::LogLevel::Trace, "SLAPSHOT", __VA_ARGS__)
#define SS_CORE_INFO(...)     ::Slapshot::Log::Print(::Slapshot::LogLevel::Info, "SLAPSHOT", __VA_ARGS__)
#define SS_CORE_WARN(...)     ::Slapshot::Log::Print(::Slapshot::LogLevel::Warn, "SLAPSHOT", __VA_ARGS__)
#define SS_CORE_ERROR(...)    ::Slapshot::Log::Print(::Slapshot::LogLevel::Error, "SLAPSHOT", __VA_ARGS__)
#define SS_CORE_CRITICAL(...) ::Slapshot::Log::Print(::Slapshot::LogLevel::Critical, "SLAPSHOT", __VA_ARGS__)

// Client log macros
#define SS_TRACE(...)         ::Slapshot::Log::Print(::Slapshot::LogLevel::Trace, "APP", __VA_ARGS__)
#define SS_INFO(...)          ::Slapshot::Log::Print(::Slapshot::LogLevel::Info, "APP", __VA_ARGS__)
#define SS_WARN(...)          ::Slapshot::Log::Print(::Slapshot::LogLevel::Warn, "APP", __VA_ARGS__)
#define SS_ERROR(...)         ::Slapshot::Log::Print(::Slapshot::LogLevel::Error, "APP", __VA_ARGS__)
#define SS_CRITICAL(...)      ::Slapshot::Log::Print(::Slapshot::LogLevel::Critical, "APP", __VA_ARGS__)
