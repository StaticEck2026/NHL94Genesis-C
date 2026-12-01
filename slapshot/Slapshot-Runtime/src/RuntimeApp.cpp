// The Slapshot runtime: plays a project's start scene. Exported games ship this executable.
//
//   Slapshot-Runtime [--project <file.ssproj>] [--headless] [--frames <n>] [--screenshot <file.png>]
//
// Without --project the runtime looks for the project an exported .app bundles in
// Contents/Resources/Project. --headless runs without a window or sound device (software
// rendering); --frames stops after n fixed 1/60 s frames; --screenshot writes the last frame.
#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Core/Application.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Process.h"
#include "Slapshot/MegaDrive/HostedConsole.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Scene/SceneSerializer.h"
#include "Slapshot/Scene/ScenePresenter.h"
#include "Slapshot/Scripting/ScriptEngine.h"

#ifdef SS_HAS_NHL94
	#include "NHL94Program.h"
#endif

#include <cstdlib>
#include <cstring>
#include <optional>

namespace Slapshot {

	struct RuntimeOptions
	{
		std::filesystem::path ProjectFile;
		bool Headless = false;
		std::optional<uint32_t> Frames;
		std::filesystem::path Screenshot;
	};

	class RuntimeLayer : public Layer
	{
	public:
		RuntimeLayer(const RuntimeOptions& options)
			: Layer("Runtime"), m_Options(options)
		{
		}

		void OnAttach() override
		{
			const std::filesystem::path& scenePath = Project::GetActive()->GetConfig().StartScene;
			m_Scene = CreateRef<Scene>();
			SceneSerializer serializer(m_Scene);
			if (scenePath.empty() || !serializer.Deserialize(Project::GetAssetFileSystemPath(scenePath)))
			{
				SS_CRITICAL("Could not load the start scene '{}': {}", scenePath.string(), serializer.GetError());
				m_Failed = true;
				Application::Get().Close();
				return;
			}
			m_Scene->OnRuntimeStart();
		}

		void OnDetach() override
		{
			if (m_Scene)
				m_Scene->OnRuntimeStop();
		}

		void OnUpdate(Timestep ts) override
		{
			if (!m_Scene || m_Failed)
				return;

			m_Scene->UpdateRuntime(ts);
			Window& window = Application::Get().GetWindow();
			m_Presenter.Present(*m_Scene, window.GetFramebufferWidth(), window.GetFramebufferHeight());

			m_Frame++;
			if (m_Options.Frames && m_Frame >= *m_Options.Frames)
				Application::Get().Close();
		}

		bool HasFailed() const { return m_Failed; }
		size_t GetScriptErrorCount() const
		{
			ScriptEngine* scripts = m_Scene ? m_Scene->GetScriptEngine() : nullptr;
			return scripts ? scripts->GetErrors().size() : 0;
		}
	private:
		RuntimeOptions m_Options;
		Ref<Scene> m_Scene;
		ScenePresenter m_Presenter;
		uint32_t m_Frame = 0;
		bool m_Failed = false;
	};

	class RuntimeApplication : public Application
	{
	public:
		RuntimeApplication(const ApplicationSpecification& specification, const RuntimeOptions& options)
			: Application(specification), m_Options(options)
		{
			m_Layer = new RuntimeLayer(options);
			PushLayer(m_Layer);
		}

		int RunToCompletion()
		{
			if (m_Options.Frames)
			{
				// Deterministic: fixed steps, no real time.
				while (IsRunning())
					RunFrame(1.0f / 60.0f);
			}
			else
			{
				Run();
			}

			if (!m_Options.Screenshot.empty())
			{
				Image frame = GetWindow().ReadBackbuffer();
				if (!frame.SavePNG(m_Options.Screenshot))
				{
					SS_ERROR("Could not write the screenshot '{}'", m_Options.Screenshot.string());
					return 1;
				}
			}
			if (m_Layer->HasFailed())
				return 1;
			return m_Layer->GetScriptErrorCount() > 0 ? 2 : 0;
		}
	private:
		RuntimeOptions m_Options;
		RuntimeLayer* m_Layer;
	};

	std::optional<std::filesystem::path> FindBundledProject()
	{
		std::filesystem::path executable = Process::GetExecutablePath();
		for (const auto& directory : { executable.parent_path() / ".." / "Resources" / "Project", executable.parent_path() / "Project" })
		{
			std::error_code error;
			if (!std::filesystem::is_directory(directory, error))
				continue;
			for (const auto& entry : std::filesystem::directory_iterator(directory, error))
			{
				if (entry.path().extension() == Project::FileExtension)
					return std::filesystem::weakly_canonical(entry.path(), error);
			}
		}
		return std::nullopt;
	}

}

int main(int argc, char** argv)
{
	using namespace Slapshot;
	Log::Init();

	RuntimeOptions options;
	for (int i = 1; i < argc; i++)
	{
		std::string argument = argv[i];
		bool hasValue = i + 1 < argc;
		if (argument == "--project" && hasValue)
			options.ProjectFile = argv[++i];
		else if (argument == "--headless")
			options.Headless = true;
		else if (argument == "--frames" && hasValue)
			options.Frames = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
		else if (argument == "--screenshot" && hasValue)
			options.Screenshot = argv[++i];
		else
		{
			std::fprintf(stderr, "usage: %s [--project file.ssproj] [--headless] [--frames n] [--screenshot file.png]\n", argv[0]);
			return 64;
		}
	}

	if (options.ProjectFile.empty())
	{
		auto bundled = FindBundledProject();
		if (!bundled)
		{
			SS_CRITICAL("No project: pass --project, or run the runtime from an exported application");
			return 1;
		}
		options.ProjectFile = *bundled;
	}

	Ref<Project> project = Project::Load(options.ProjectFile);
	if (!project)
		return 1;

#ifdef SS_HAS_NHL94
	MegaDrive::HostedProgramRegistry::Register(SlapshotNHL94Program());
#endif

	ApplicationSpecification specification;
	specification.Name = project->GetConfig().Name;
	specification.WindowWidth = project->GetConfig().WindowWidth;
	specification.WindowHeight = project->GetConfig().WindowHeight;
	specification.VSync = project->GetConfig().VSync;
	specification.Headless = options.Headless;

	AudioEngine::Init(options.Headless ? AudioBackend::None : AudioBackend::Default);
	int status = 0;
	{
		RuntimeApplication application(specification, options);
		status = application.RunToCompletion();
	}
	AudioEngine::Shutdown();
	Project::SetActive(nullptr);
	Log::Shutdown();
	return status;
}
