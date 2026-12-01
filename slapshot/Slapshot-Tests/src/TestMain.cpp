#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "Slapshot/Core/Log.h"

#include <cstdlib>
#include <string_view>

int main(int argc, char** argv)
{
	Slapshot::Log::Init();
	// Many tests provoke errors on purpose. The engine's log stays off the console unless
	// SLAPSHOT_TEST_LOG=1, so test output shows test results only.
	const char* showLog = std::getenv("SLAPSHOT_TEST_LOG");
	bool console = showLog && std::string_view(showLog) == "1";
	Slapshot::Log::SetLevel(console ? Slapshot::LogLevel::Trace : Slapshot::LogLevel::Warn);
	Slapshot::Log::SetConsoleEnabled(console);

	doctest::Context context(argc, argv);
	int result = context.run();

	Slapshot::Log::Shutdown();
	return result;
}
