#include "Platform/Headless/HeadlessWindow.h"

#include "Slapshot/Events/ApplicationEvent.h"

namespace Slapshot {

	HeadlessWindow::HeadlessWindow(const WindowProps& props)
		: m_Title(props.Title), m_Width(props.Width), m_Height(props.Height), m_VSync(props.VSync)
	{
		m_Context = CreateScope<SoftwareContext>(m_Width, m_Height);
		m_Context->Init();
	}

	void HeadlessWindow::OnUpdate()
	{
		m_Context->SwapBuffers();
	}

	void HeadlessWindow::Resize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			return;

		m_Width = width;
		m_Height = height;
		m_Context->Resize(width, height);

		if (m_EventCallback)
		{
			WindowResizeEvent event(width, height);
			m_EventCallback(event);
		}
	}

	void HeadlessWindow::RequestClose()
	{
		if (m_EventCallback)
		{
			WindowCloseEvent event;
			m_EventCallback(event);
		}
	}

}
