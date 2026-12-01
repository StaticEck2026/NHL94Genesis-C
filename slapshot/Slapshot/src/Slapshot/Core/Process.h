#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Slapshot {

	struct ProcessResult
	{
		// False when the program could not be started at all (see Output for why).
		bool Started = false;
		bool TimedOut = false;
		int ExitCode = -1;
		// Standard output and standard error, interleaved.
		std::string Output;

		bool Succeeded() const { return Started && !TimedOut && ExitCode == 0; }
	};

	// Runs external tools (compilers, linkers) without a shell, so arguments are never
	// interpreted: each element of `arguments` reaches the program as one argument.
	class Process
	{
	public:
		static ProcessResult Run(const std::filesystem::path& program, const std::vector<std::string>& arguments,
			const std::filesystem::path& workingDirectory = {}, std::chrono::milliseconds timeout = std::chrono::minutes(2));

		// Looks a program up in the directories of PATH and `extraDirectories`.
		static std::optional<std::filesystem::path> FindExecutable(const std::string& name, const std::vector<std::filesystem::path>& extraDirectories = {});

		// The running executable's path.
		static std::filesystem::path GetExecutablePath();
	};

}
