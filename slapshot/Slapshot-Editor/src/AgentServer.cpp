#include "AgentServer.h"

#include "Slapshot/Core/Application.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <future>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace Slapshot {

	namespace {

		// Requests longer than this are rejected (a runaway client must not exhaust memory).
		constexpr size_t c_MaxRequestSize = 64 * 1024 * 1024;

		bool WriteAll(int fd, const std::string& text)
		{
			size_t written = 0;
			while (written < text.size())
			{
				ssize_t count = write(fd, text.data() + written, text.size() - written);
				if (count < 0 && errno == EINTR)
					continue;
				if (count <= 0)
					return false;
				written += static_cast<size_t>(count);
			}
			return true;
		}

	}

	AgentServer::AgentServer(AgentProtocol& protocol)
		: m_Protocol(protocol)
	{
	}

	AgentServer::~AgentServer()
	{
		m_Stop = true;
		if (m_Thread.joinable())
			m_Thread.join();
		if (m_ListenSocket >= 0)
		{
			close(m_ListenSocket);
			std::error_code error;
			std::filesystem::remove(m_SocketPath, error);
		}
	}

	std::string AgentServer::ExecuteOnMainThread(const std::string& line)
	{
		auto reply = std::make_shared<std::promise<std::string>>();
		std::future<std::string> future = reply->get_future();
		AgentProtocol* protocol = &m_Protocol;
		Application::Get().SubmitToMainThread([protocol, reply, line]
		{
			std::string text = protocol->ExecuteLine(line);
			if (protocol->IsQuitRequested())
				Application::Get().Close();
			reply->set_value(std::move(text));
		});

		// The editor may be closing: give up then instead of waiting forever.
		while (future.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready)
		{
			if (m_Stop)
				return R"({"ok":false,"error":"the editor is shutting down"})";
		}
		return future.get();
	}

	void AgentServer::ServeConnection(int input, int output)
	{
		std::string buffer;
		char chunk[65536];
		while (!m_Stop)
		{
			pollfd descriptor{ input, POLLIN, 0 };
			int ready = poll(&descriptor, 1, 100);
			if (ready < 0 && errno == EINTR)
				continue;
			if (ready <= 0)
				continue;

			ssize_t count = read(input, chunk, sizeof(chunk));
			if (count < 0 && errno == EINTR)
				continue;
			if (count <= 0)
				return;
			buffer.append(chunk, static_cast<size_t>(count));

			size_t newline;
			while ((newline = buffer.find('\n')) != std::string::npos)
			{
				std::string line = buffer.substr(0, newline);
				buffer.erase(0, newline + 1);
				if (line.find_first_not_of(" \t\r") == std::string::npos)
					continue;
				if (!WriteAll(output, ExecuteOnMainThread(line) + "\n"))
					return;
				if (m_Protocol.IsQuitRequested())
					return;
			}
			if (buffer.size() > c_MaxRequestSize)
			{
				WriteAll(output, R"({"ok":false,"error":"request too large"})" "\n");
				return;
			}
		}
	}

	Scope<AgentServer> AgentServer::StartStdio(AgentProtocol& protocol)
	{
		Scope<AgentServer> server(new AgentServer(protocol));
		AgentServer* self = server.get();
		server->m_Thread = std::thread([self]
		{
			self->ServeConnection(STDIN_FILENO, STDOUT_FILENO);
			// End of input ends the session.
			if (!self->m_Stop)
				Application::Get().SubmitToMainThread([] { Application::Get().Close(); });
		});
		return server;
	}

	Scope<AgentServer> AgentServer::StartSocket(AgentProtocol& protocol, const std::filesystem::path& socketPath, std::string& error)
	{
		sockaddr_un address{};
		std::string path = socketPath.string();
		if (path.empty() || path.size() >= sizeof(address.sun_path))
		{
			error = std::format("the socket path must be 1-{} characters", sizeof(address.sun_path) - 1);
			return nullptr;
		}

		int listenSocket = socket(AF_UNIX, SOCK_STREAM, 0);
		if (listenSocket < 0)
		{
			error = std::format("socket(): {}", std::strerror(errno));
			return nullptr;
		}
		std::error_code removeError;
		std::filesystem::remove(socketPath, removeError);
		address.sun_family = AF_UNIX;
		std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
		if (bind(listenSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || listen(listenSocket, 4) != 0)
		{
			error = std::format("could not listen on '{}': {}", path, std::strerror(errno));
			close(listenSocket);
			return nullptr;
		}

		Scope<AgentServer> server(new AgentServer(protocol));
		server->m_ListenSocket = listenSocket;
		server->m_SocketPath = socketPath;
		AgentServer* self = server.get();
		server->m_Thread = std::thread([self] { self->SocketLoop(); });
		return server;
	}

	void AgentServer::SocketLoop()
	{
		while (!m_Stop && !m_Protocol.IsQuitRequested())
		{
			pollfd descriptor{ m_ListenSocket, POLLIN, 0 };
			if (poll(&descriptor, 1, 100) <= 0)
				continue;
			int connection = accept(m_ListenSocket, nullptr, nullptr);
			if (connection < 0)
				continue;
			ServeConnection(connection, connection);
			close(connection);
		}
	}

}
