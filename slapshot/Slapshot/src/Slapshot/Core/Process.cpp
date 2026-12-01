#include "Slapshot/Core/Process.h"

#include "Slapshot/Core/Base.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef SS_PLATFORM_MACOS
	#include <mach-o/dyld.h>
#endif

extern char** environ;

namespace Slapshot {

	namespace {

		// Output beyond this is dropped (a runaway tool must not exhaust memory).
		constexpr size_t c_MaxOutput = 4 * 1024 * 1024;

	}

	ProcessResult Process::Run(const std::filesystem::path& program, const std::vector<std::string>& arguments,
		const std::filesystem::path& workingDirectory, std::chrono::milliseconds timeout)
	{
		ProcessResult result;

		int pipeFds[2];
		if (pipe(pipeFds) != 0)
		{
			result.Output = std::format("could not create a pipe: {}", std::strerror(errno));
			return result;
		}
		fcntl(pipeFds[0], F_SETFD, FD_CLOEXEC);

		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init(&actions);
		posix_spawn_file_actions_adddup2(&actions, pipeFds[1], STDOUT_FILENO);
		posix_spawn_file_actions_adddup2(&actions, pipeFds[1], STDERR_FILENO);
		posix_spawn_file_actions_addclose(&actions, pipeFds[0]);
		posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
		// Changes the child's directory only (glibc 2.29+, macOS 10.15+).
		std::string directoryString = workingDirectory.string();
		if (!workingDirectory.empty())
			posix_spawn_file_actions_addchdir_np(&actions, directoryString.c_str());

		std::string programString = program.string();
		std::vector<std::string> argumentStrings;
		argumentStrings.push_back(programString);
		argumentStrings.insert(argumentStrings.end(), arguments.begin(), arguments.end());
		std::vector<char*> argv;
		for (std::string& argument : argumentStrings)
			argv.push_back(argument.data());
		argv.push_back(nullptr);

		pid_t pid = 0;
		int spawnError = posix_spawn(&pid, programString.c_str(), &actions, nullptr, argv.data(), environ);
		posix_spawn_file_actions_destroy(&actions);
		close(pipeFds[1]);

		if (spawnError != 0)
		{
			close(pipeFds[0]);
			result.Output = std::format("could not start '{}': {}", programString, std::strerror(spawnError));
			return result;
		}
		result.Started = true;

		auto deadline = std::chrono::steady_clock::now() + timeout;
		char buffer[4096];
		for (;;)
		{
			auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
			if (remaining.count() <= 0)
			{
				result.TimedOut = true;
				kill(pid, SIGKILL);
				break;
			}

			pollfd descriptor{ pipeFds[0], POLLIN, 0 };
			int ready = poll(&descriptor, 1, static_cast<int>(std::min<int64_t>(remaining.count(), 1000)));
			if (ready < 0 && errno == EINTR)
				continue;
			if (ready <= 0)
				continue;

			ssize_t count = read(pipeFds[0], buffer, sizeof(buffer));
			if (count <= 0)
				break;
			if (result.Output.size() < c_MaxOutput)
				result.Output.append(buffer, static_cast<size_t>(count));
		}
		close(pipeFds[0]);

		int status = 0;
		while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		{
		}
		if (WIFEXITED(status))
			result.ExitCode = WEXITSTATUS(status);
		else if (WIFSIGNALED(status))
			result.ExitCode = 128 + WTERMSIG(status);
		return result;
	}

	std::optional<std::filesystem::path> Process::FindExecutable(const std::string& name, const std::vector<std::filesystem::path>& extraDirectories)
	{
		if (name.find('/') != std::string::npos)
			return access(name.c_str(), X_OK) == 0 ? std::optional<std::filesystem::path>(name) : std::nullopt;

		std::vector<std::filesystem::path> directories;
		if (const char* path = std::getenv("PATH"))
		{
			std::string paths = path;
			size_t start = 0;
			while (start <= paths.size())
			{
				size_t end = paths.find(':', start);
				if (end == std::string::npos)
					end = paths.size();
				if (end > start)
					directories.emplace_back(paths.substr(start, end - start));
				start = end + 1;
			}
		}
		directories.insert(directories.end(), extraDirectories.begin(), extraDirectories.end());

		for (const auto& directory : directories)
		{
			std::filesystem::path candidate = directory / name;
			if (access(candidate.c_str(), X_OK) == 0 && !std::filesystem::is_directory(candidate))
				return candidate;
		}
		return std::nullopt;
	}

	std::filesystem::path Process::GetExecutablePath()
	{
#ifdef SS_PLATFORM_MACOS
		uint32_t size = 0;
		_NSGetExecutablePath(nullptr, &size);
		std::string path(size, '\0');
		if (_NSGetExecutablePath(path.data(), &size) != 0)
			return {};
		path.resize(std::strlen(path.c_str()));
		std::error_code error;
		return std::filesystem::weakly_canonical(path, error);
#else
		std::error_code error;
		return std::filesystem::read_symlink("/proc/self/exe", error);
#endif
	}

}
