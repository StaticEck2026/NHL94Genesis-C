#pragma once

#include "AgentProtocol.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

namespace Slapshot {

	// Serves the agent protocol to another process while the editor runs: one JSON request per
	// line in, one reply per line out, over standard input/output or a Unix domain socket. Each
	// request is executed on the main thread between frames, so commands never race the editor.
	class AgentServer
	{
	public:
		~AgentServer();

		AgentServer(const AgentServer&) = delete;
		AgentServer& operator=(const AgentServer&) = delete;

		static Scope<AgentServer> StartStdio(AgentProtocol& protocol);
		// Listens on `socketPath` (replacing a stale socket file). Returns nullptr with `error` set.
		static Scope<AgentServer> StartSocket(AgentProtocol& protocol, const std::filesystem::path& socketPath, std::string& error);
	private:
		explicit AgentServer(AgentProtocol& protocol);

		void ServeConnection(int input, int output);
		void SocketLoop();
		std::string ExecuteOnMainThread(const std::string& line);
	private:
		AgentProtocol& m_Protocol;
		std::thread m_Thread;
		std::atomic<bool> m_Stop{ false };
		int m_ListenSocket = -1;
		std::filesystem::path m_SocketPath;
	};

}
