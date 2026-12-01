// The Slapshot editor.
//
//   Slapshot-Editor [--project <file.ssproj>] [--headless] [--agent | --agent-socket <path>]
//                   [--frames <n>] [--screenshot <file.png>] [--size <width>x<height>]
//
// --agent serves the agent protocol on standard input/output (one JSON request per line) while
// the editor runs; --agent-socket serves it on a Unix domain socket so separate commands can
// reach a long-running editor (tools/slapshot_agent.py is a client). --headless runs without a
// window or sound device. --frames exits after n frames; --screenshot saves the editor window.
#include "AgentServer.h"
#include "EditorLayer.h"
#include "ImGui/ImGuiLayer.h"

#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Core/Application.h"
#include "Slapshot/MegaDrive/HostedConsole.h"

#ifdef SS_HAS_NHL94
	#include "NHL94Program.h"
#endif

#include <chrono>
#include <cstdlib>
#include <optional>
#include <thread>

namespace Slapshot {

	struct EditorOptions
	{
		std::filesystem::path Project;
		bool Headless = false;
		bool AgentStdio = false;
		std::filesystem::path AgentSocket;
		std::optional<uint32_t> Frames;
		std::filesystem::path Screenshot;
		uint32_t Width = 1600, Height = 900;
	};

	class EditorApplication : public Application
	{
	public:
		EditorApplication(const ApplicationSpecification& specification, const EditorOptions& options)
			: Application(specification), m_Options(options)
		{
			m_ImGui = new ImGuiLayer();
			PushOverlay(m_ImGui);
			m_Editor = new EditorLayer(*m_ImGui);
			PushLayer(m_Editor);
		}

		~EditorApplication() override
		{
			// The server executes commands on the editor; stop it first.
			m_Server.reset();
		}

		int RunEditor()
		{
			if (!m_Options.Project.empty())
			{
				std::string error;
				if (!m_Editor->GetContext().OpenProject(m_Options.Project, error))
				{
					SS_ERROR("{}", error);
					return 1;
				}
			}

			if (m_Options.AgentStdio)
			{
				// Standard output carries protocol replies only; logs go to standard error.
				m_Server = AgentServer::StartStdio(m_Editor->GetProtocol());
			}
			else if (!m_Options.AgentSocket.empty())
			{
				std::string error;
				m_Server = AgentServer::StartSocket(m_Editor->GetProtocol(), m_Options.AgentSocket, error);
				if (!m_Server)
				{
					SS_ERROR("{}", error);
					return 1;
				}
				SS_INFO("Agent protocol on {}", m_Options.AgentSocket.string());
			}

			// Headless frames are paced to 60 per second unless a frame count was asked for.
			const auto period = std::chrono::microseconds(16667);
			auto next = std::chrono::steady_clock::now();
			uint32_t frame = 0;
			while (IsRunning())
			{
				if (m_Options.Headless && !m_Options.Frames)
				{
					std::this_thread::sleep_until(next);
					next += period;
				}
				RunFrame(1.0f / 60.0f);
				if (m_Options.Frames && ++frame >= *m_Options.Frames)
					Close();
			}

			if (!m_Options.Screenshot.empty() && !GetWindow().ReadBackbuffer().SavePNG(m_Options.Screenshot))
			{
				SS_ERROR("Could not write '{}'", m_Options.Screenshot.string());
				return 1;
			}
			return 0;
		}
	private:
		EditorOptions m_Options;
		ImGuiLayer* m_ImGui;
		EditorLayer* m_Editor;
		Scope<AgentServer> m_Server;
	};

}

int main(int argc, char** argv)
{
	using namespace Slapshot;
	Log::Init();

	EditorOptions options;
	for (int i = 1; i < argc; i++)
	{
		std::string argument = argv[i];
		bool hasValue = i + 1 < argc;
		if (argument == "--project" && hasValue)
			options.Project = argv[++i];
		else if (argument == "--headless")
			options.Headless = true;
		else if (argument == "--agent")
			options.AgentStdio = true;
		else if (argument == "--agent-socket" && hasValue)
			options.AgentSocket = argv[++i];
		else if (argument == "--frames" && hasValue)
			options.Frames = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
		else if (argument == "--screenshot" && hasValue)
			options.Screenshot = argv[++i];
		else if (argument == "--size" && hasValue)
		{
			unsigned width = 0, height = 0;
			if (std::sscanf(argv[++i], "%ux%u", &width, &height) != 2 || width < 320 || height < 240)
			{
				std::fprintf(stderr, "--size takes WIDTHxHEIGHT, at least 320x240\n");
				return 64;
			}
			options.Width = width;
			options.Height = height;
		}
		else
		{
			std::fprintf(stderr, "usage: %s [--project file.ssproj] [--headless] [--agent | --agent-socket path] [--frames n] [--screenshot file.png] [--size WxH]\n", argv[0]);
			return 64;
		}
	}

#ifdef SS_HAS_NHL94
	MegaDrive::HostedProgramRegistry::Register(SlapshotNHL94Program());
#endif

	ApplicationSpecification specification;
	specification.Name = "Slapshot Editor";
	specification.WindowWidth = options.Width;
	specification.WindowHeight = options.Height;
	specification.Headless = options.Headless;

	AudioEngine::Init(options.Headless ? AudioBackend::None : AudioBackend::Default);
	int status = 0;
	{
		EditorApplication application(specification, options);
		status = application.RunEditor();
	}
	AudioEngine::Shutdown();
	Log::Shutdown();
	return status;
}
