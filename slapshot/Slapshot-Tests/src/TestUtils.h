#pragma once

#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Renderer/Renderer.h"

#include <atomic>
#include <filesystem>
#include <string>

namespace Slapshot::Tests {

	// A fresh, empty directory under the build tree that is removed again when the test ends.
	class TempDirectory
	{
	public:
		TempDirectory()
		{
			static std::atomic<uint32_t> s_Counter{ 0 };
			m_Path = std::filesystem::path(SS_TEST_TEMP_DIR) / ("t" + std::to_string(s_Counter++));
			(void)FileSystem::Remove(m_Path);
			(void)FileSystem::CreateDirectories(m_Path);
		}

		~TempDirectory()
		{
			(void)FileSystem::Remove(m_Path);
		}

		TempDirectory(const TempDirectory&) = delete;
		TempDirectory& operator=(const TempDirectory&) = delete;

		const std::filesystem::path& GetPath() const { return m_Path; }
		std::filesystem::path operator/(const std::string& name) const { return m_Path / name; }

		void Write(const std::string& name, const std::string& text) const
		{
			(void)FileSystem::WriteText(m_Path / name, text);
		}
	private:
		std::filesystem::path m_Path;
	};

	// Everything a scene needs to run headless: the software renderer, a silent audio engine and
	// a project whose asset directory is a temporary folder.
	class EngineFixture
	{
	public:
		EngineFixture()
		{
			RendererAPI::SetAPI(RendererAPI::API::Software);
			Renderer::Init();
			AudioEngine::Init(AudioBackend::None);
			Input::Reset();

			Ref<Project> project = Project::New(Assets.GetPath(), "Test");
			project->GetConfig().AssetDirectory = ".";
		}

		~EngineFixture()
		{
			Project::SetActive(nullptr);
			AssetManager::Clear();
			Input::Reset();
			AudioEngine::Shutdown();
			Renderer::Shutdown();
		}

		EngineFixture(const EngineFixture&) = delete;
		EngineFixture& operator=(const EngineFixture&) = delete;

		TempDirectory Assets;
	};

	// Silences the console for tests that provoke errors on purpose.
	class QuietLog
	{
	public:
		QuietLog()
			: m_WasEnabled(Log::IsConsoleEnabled())
		{
			Log::SetConsoleEnabled(false);
		}

		~QuietLog() { Log::SetConsoleEnabled(m_WasEnabled); }

		QuietLog(const QuietLog&) = delete;
		QuietLog& operator=(const QuietLog&) = delete;
	private:
		bool m_WasEnabled;
	};

}
