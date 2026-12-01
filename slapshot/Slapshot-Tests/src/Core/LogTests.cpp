#include <doctest/doctest.h>

#include "Slapshot/Core/Base.h"

#include <string>
#include <vector>

using namespace Slapshot;

TEST_CASE("Log delivers formatted messages to sinks and honours the level filter")
{
	LogLevel previous = Log::GetLevel();
	bool console = Log::IsConsoleEnabled();
	Log::SetConsoleEnabled(false);
	Log::SetLevel(LogLevel::Info);

	std::vector<std::string> received;
	uint32_t sink = Log::AddSink([&](const LogMessage& message)
	{
		received.push_back(std::string(message.Logger) + ":" + Log::LevelToString(message.Level) + ":" + std::string(message.Text));
	});

	SS_CORE_TRACE("dropped {}", 1);
	SS_CORE_INFO("value {}", 42);
	SS_ERROR("client {}", "msg");

	Log::RemoveSink(sink);
	SS_CORE_ERROR("after removal");

	REQUIRE(received.size() == 2);
	CHECK(received[0] == "SLAPSHOT:info:value 42");
	CHECK(received[1] == "APP:error:client msg");

	Log::SetLevel(previous);
	Log::SetConsoleEnabled(console);
}
