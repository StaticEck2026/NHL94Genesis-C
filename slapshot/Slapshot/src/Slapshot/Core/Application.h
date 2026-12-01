#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Core/LayerStack.h"
#include "Slapshot/Core/Timestep.h"
#include "Slapshot/Core/Window.h"
#include "Slapshot/Events/ApplicationEvent.h"
#include "Slapshot/Events/Event.h"

#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

int main(int argc, char** argv);

namespace Slapshot {

	struct ApplicationCommandLineArgs
	{
		int Count = 0;
		char** Args = nullptr;

		const char* operator[](int index) const
		{
			SS_CORE_ASSERT(index < Count);
			return Args[index];
		}
	};

	struct ApplicationSpecification
	{
		std::string Name = "Slapshot Application";
		std::string WorkingDirectory;
		ApplicationCommandLineArgs CommandLineArgs;
		uint32_t WindowWidth = 1280;
		uint32_t WindowHeight = 720;
		bool VSync = true;
		// Run without an OS window or audio device, drawing with the software renderer.
		bool Headless = false;
	};

	class Application
	{
	public:
		Application(const ApplicationSpecification& specification);
		virtual ~Application();

		Application(const Application&) = delete;
		Application& operator=(const Application&) = delete;

		void OnEvent(Event& e);

		void PushLayer(Layer* layer);
		void PushOverlay(Layer* layer);

		Window& GetWindow() { return *m_Window; }

		void Close();
		bool IsRunning() const { return m_Running; }

		static Application& Get() { return *s_Instance; }
		static bool HasInstance() { return s_Instance != nullptr; }

		const ApplicationSpecification& GetSpecification() const { return m_Specification; }

		// Runs frames with real elapsed time until Close() is called or the window closes.
		void Run();
		// Runs exactly one frame with the given timestep. Run() is a loop around this; tests and
		// agent tools call it directly for deterministic stepping.
		void RunFrame(Timestep timestep);

		// Queues work to run on the main thread at the start of the next frame.
		void SubmitToMainThread(const std::function<void()>& function);
	private:
		bool OnWindowClose(WindowCloseEvent& e);
		bool OnWindowResize(WindowResizeEvent& e);

		void ExecuteMainThreadQueue();
	private:
		ApplicationSpecification m_Specification;
		Scope<Window> m_Window;
		bool m_Running = true;
		bool m_Minimized = false;
		LayerStack m_LayerStack;
		std::chrono::steady_clock::time_point m_LastFrameTime;

		std::vector<std::function<void()>> m_MainThreadQueue;
		std::mutex m_MainThreadQueueMutex;
	private:
		static Application* s_Instance;
	};

	// To be defined in CLIENT
	Application* CreateApplication(ApplicationCommandLineArgs args);

}
