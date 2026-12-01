#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Events/Event.h"
#include "Slapshot/Renderer/Image.h"

#include <functional>
#include <string>

namespace Slapshot {

	struct WindowProps
	{
		std::string Title;
		// Size in points (logical units). The framebuffer may be larger on Retina displays.
		uint32_t Width;
		uint32_t Height;
		bool VSync;
		bool Resizable;
		// No OS window: an in-memory surface drawn by the software renderer.
		bool Headless;

		WindowProps(const std::string& title = "Slapshot", uint32_t width = 1280, uint32_t height = 720, bool vsync = true, bool resizable = true, bool headless = false)
			: Title(title), Width(width), Height(height), VSync(vsync), Resizable(resizable), Headless(headless)
		{
		}
	};

	// A desktop window (or its headless stand-in) that owns the presentation surface.
	class Window
	{
	public:
		using EventCallbackFn = std::function<void(Event&)>;

		virtual ~Window() = default;

		// Polls OS events and presents the back buffer.
		virtual void OnUpdate() = 0;

		virtual uint32_t GetWidth() const = 0;
		virtual uint32_t GetHeight() const = 0;
		// Size of the drawable surface in pixels (Width x content scale on HiDPI displays).
		virtual uint32_t GetFramebufferWidth() const = 0;
		virtual uint32_t GetFramebufferHeight() const = 0;
		virtual float GetContentScale() const = 0;

		virtual void SetEventCallback(const EventCallbackFn& callback) = 0;
		virtual void SetVSync(bool enabled) = 0;
		virtual bool IsVSync() const = 0;
		virtual void SetTitle(const std::string& title) = 0;

		// The platform's native handle (GLFWwindow* on macOS, nullptr when headless).
		virtual void* GetNativeWindow() const = 0;

		// The most recently presented frame, for screenshots.
		virtual Image ReadBackbuffer() = 0;

		static Scope<Window> Create(const WindowProps& props = WindowProps());
	};

}
