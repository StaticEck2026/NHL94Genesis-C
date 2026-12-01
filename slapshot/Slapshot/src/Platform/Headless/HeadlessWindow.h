#pragma once

#include "Platform/Software/SoftwareContext.h"
#include "Slapshot/Core/Window.h"

namespace Slapshot {

	// A window with no OS presence: an in-memory back buffer drawn by the software renderer.
	// Used by tests, by CI and when an AI agent drives the editor without a display.
	class HeadlessWindow : public Window
	{
	public:
		HeadlessWindow(const WindowProps& props);
		~HeadlessWindow() override = default;

		void OnUpdate() override;

		uint32_t GetWidth() const override { return m_Width; }
		uint32_t GetHeight() const override { return m_Height; }
		uint32_t GetFramebufferWidth() const override { return m_Width; }
		uint32_t GetFramebufferHeight() const override { return m_Height; }
		float GetContentScale() const override { return 1.0f; }

		void SetEventCallback(const EventCallbackFn& callback) override { m_EventCallback = callback; }
		void SetVSync(bool enabled) override { m_VSync = enabled; }
		bool IsVSync() const override { return m_VSync; }
		void SetTitle(const std::string& title) override { m_Title = title; }

		void* GetNativeWindow() const override { return nullptr; }
		Image ReadBackbuffer() override { return m_Context->ReadBackbuffer(); }

		// Simulates the user resizing the window; raises a WindowResizeEvent.
		void Resize(uint32_t width, uint32_t height);
		// Simulates the user closing the window; raises a WindowCloseEvent.
		void RequestClose();
	private:
		std::string m_Title;
		uint32_t m_Width, m_Height;
		bool m_VSync;
		EventCallbackFn m_EventCallback;
		Scope<SoftwareContext> m_Context;
	};

}
