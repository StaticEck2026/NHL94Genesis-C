#include "Slapshot/Core/Log.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <utility>
#include <vector>

namespace Slapshot {

	namespace {

		struct LogState
		{
			std::mutex Mutex;
			std::vector<std::pair<uint32_t, Log::Sink>> Sinks;
			uint32_t NextSinkID = 1;
			std::atomic<LogLevel> Level = LogLevel::Trace;
			std::atomic<bool> ConsoleEnabled = true;
		};

		LogState& GetState()
		{
			static LogState s_State;
			return s_State;
		}

	}

	void Log::Init()
	{
		SetLevel(LogLevel::Trace);
		SetConsoleEnabled(true);
	}

	void Log::Shutdown()
	{
		LogState& state = GetState();
		std::scoped_lock lock(state.Mutex);
		state.Sinks.clear();
	}

	void Log::SetLevel(LogLevel level)
	{
		GetState().Level = level;
	}

	LogLevel Log::GetLevel()
	{
		return GetState().Level;
	}

	uint32_t Log::AddSink(Sink sink)
	{
		LogState& state = GetState();
		std::scoped_lock lock(state.Mutex);
		uint32_t id = state.NextSinkID++;
		state.Sinks.emplace_back(id, std::move(sink));
		return id;
	}

	void Log::RemoveSink(uint32_t id)
	{
		LogState& state = GetState();
		std::scoped_lock lock(state.Mutex);
		std::erase_if(state.Sinks, [id](const auto& entry) { return entry.first == id; });
	}

	void Log::SetConsoleEnabled(bool enabled)
	{
		GetState().ConsoleEnabled = enabled;
	}

	bool Log::IsConsoleEnabled()
	{
		return GetState().ConsoleEnabled;
	}

	void Log::Write(LogLevel level, std::string_view logger, std::string_view text)
	{
		LogState& state = GetState();
		if (level < state.Level.load() || level == LogLevel::Off)
			return;

		std::scoped_lock lock(state.Mutex);
		if (state.ConsoleEnabled)
		{
			auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
			std::string line = std::format("[{:%H:%M:%S}] {} [{}]: {}\n", now, logger, LevelToString(level), text);
			std::fwrite(line.data(), 1, line.size(), stderr);
		}

		LogMessage message{ level, logger, text };
		for (auto& [id, sink] : state.Sinks)
			sink(message);
	}

	const char* Log::LevelToString(LogLevel level)
	{
		switch (level)
		{
			case LogLevel::Trace:    return "trace";
			case LogLevel::Info:     return "info";
			case LogLevel::Warn:     return "warn";
			case LogLevel::Error:    return "error";
			case LogLevel::Critical: return "critical";
			case LogLevel::Off:      return "off";
		}
		return "unknown";
	}

}
