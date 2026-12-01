#include "Slapshot/Core/Application.h"

#include "Slapshot/Core/Input.h"
#include "Slapshot/Renderer/Renderer.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <filesystem>

namespace Slapshot {

	Application* Application::s_Instance = nullptr;

	Application::Application(const ApplicationSpecification& specification)
		: m_Specification(specification)
	{
		SS_CORE_VERIFY(!s_Instance);
		s_Instance = this;

		// Set working directory here
		if (!m_Specification.WorkingDirectory.empty())
		{
			std::error_code error;
			std::filesystem::current_path(m_Specification.WorkingDirectory, error);
			if (error)
				SS_CORE_ERROR("Could not change the working directory to '{}': {}", m_Specification.WorkingDirectory, error.message());
		}

#ifdef SS_PLATFORM_MACOS_WINDOWING
		// Metal unless headless. SLAPSHOT_RENDERER=software selects the software renderer (shown
		// through Metal), the reference implementation, for comparison or as a fallback.
		const char* renderer = std::getenv("SLAPSHOT_RENDERER");
		bool software = m_Specification.Headless || (renderer && std::string_view(renderer) == "software");
		RendererAPI::SetAPI(software ? RendererAPI::API::Software : RendererAPI::API::Metal);
#else
		RendererAPI::SetAPI(RendererAPI::API::Software);
#endif

		WindowProps props(m_Specification.Name, m_Specification.WindowWidth, m_Specification.WindowHeight, m_Specification.VSync, true, m_Specification.Headless);
		m_Window = Window::Create(props);
		m_Window->SetEventCallback(SS_BIND_EVENT_FN(Application::OnEvent));

		Renderer::Init();
		Renderer::OnWindowResize(m_Window->GetFramebufferWidth(), m_Window->GetFramebufferHeight());

		m_LastFrameTime = std::chrono::steady_clock::now();
	}

	Application::~Application()
	{
		// Layers may own renderer resources, so they go first, then the renderer, then the window.
		while (m_LayerStack.GetSize() > 0)
		{
			Layer* layer = *(m_LayerStack.end() - 1);
			m_LayerStack.PopOverlay(layer);
			m_LayerStack.PopLayer(layer);
			delete layer;
		}

		Renderer::Shutdown();
		m_Window.reset();
		Input::Reset();
		s_Instance = nullptr;
	}

	void Application::PushLayer(Layer* layer)
	{
		m_LayerStack.PushLayer(layer);
	}

	void Application::PushOverlay(Layer* layer)
	{
		m_LayerStack.PushOverlay(layer);
	}

	void Application::Close()
	{
		m_Running = false;
	}

	void Application::SubmitToMainThread(const std::function<void()>& function)
	{
		std::scoped_lock<std::mutex> lock(m_MainThreadQueueMutex);

		m_MainThreadQueue.emplace_back(function);
	}

	void Application::OnEvent(Event& e)
	{
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<WindowCloseEvent>(SS_BIND_EVENT_FN(Application::OnWindowClose));
		dispatcher.Dispatch<WindowResizeEvent>(SS_BIND_EVENT_FN(Application::OnWindowResize));

		for (auto it = m_LayerStack.rbegin(); it != m_LayerStack.rend(); ++it)
		{
			if (e.Handled)
				break;
			(*it)->OnEvent(e);
		}
	}

	void Application::Run()
	{
		m_LastFrameTime = std::chrono::steady_clock::now();
		while (m_Running)
		{
			auto time = std::chrono::steady_clock::now();
			float seconds = std::chrono::duration<float>(time - m_LastFrameTime).count();
			m_LastFrameTime = time;
			// A debugger pause or a dragged window must not turn into one enormous step.
			RunFrame(std::min(seconds, 0.25f));
		}
	}

	void Application::RunFrame(Timestep timestep)
	{
		ExecuteMainThreadQueue();

		if (!m_Minimized)
		{
			for (Layer* layer : m_LayerStack)
				layer->OnUpdate(timestep);
		}

		Input::OnFrameEnd();
		m_Window->OnUpdate();
	}

	bool Application::OnWindowClose(WindowCloseEvent& e)
	{
		(void)e;
		m_Running = false;
		return true;
	}

	bool Application::OnWindowResize(WindowResizeEvent& e)
	{
		if (e.GetWidth() == 0 || e.GetHeight() == 0)
		{
			m_Minimized = true;
			return false;
		}

		m_Minimized = false;
		Renderer::OnWindowResize(m_Window->GetFramebufferWidth(), m_Window->GetFramebufferHeight());

		return false;
	}

	void Application::ExecuteMainThreadQueue()
	{
		std::vector<std::function<void()>> queue;
		{
			std::scoped_lock<std::mutex> lock(m_MainThreadQueueMutex);
			queue.swap(m_MainThreadQueue);
		}

		// Run outside the lock so queued work may itself submit more work.
		for (auto& function : queue)
			function();
	}

}
