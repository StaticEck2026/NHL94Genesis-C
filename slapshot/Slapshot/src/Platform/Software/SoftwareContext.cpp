#include "Platform/Software/SoftwareContext.h"

#include "Platform/Software/SoftwareRendererAPI.h"

namespace Slapshot {

	SoftwareContext::SoftwareContext(uint32_t width, uint32_t height)
		: m_Backbuffer(width, height, PackRGBA(0, 0, 0)), m_Presented(width, height, PackRGBA(0, 0, 0))
	{
	}

	SoftwareContext::~SoftwareContext()
	{
		SoftwareRendererAPI::SetBackbuffer(nullptr);
	}

	void SoftwareContext::Init()
	{
		SoftwareRendererAPI::SetBackbuffer(&m_Backbuffer);
		SoftwareRendererAPI::SetCurrentViewport(0, 0, m_Backbuffer.Width, m_Backbuffer.Height);
	}

	void SoftwareContext::SwapBuffers()
	{
		m_Presented = m_Backbuffer;
	}

	void SoftwareContext::Resize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0 || (width == m_Backbuffer.Width && height == m_Backbuffer.Height))
			return;
		m_Backbuffer = Image(width, height, PackRGBA(0, 0, 0));
		m_Presented = Image(width, height, PackRGBA(0, 0, 0));
		SoftwareRendererAPI::SetBackbuffer(&m_Backbuffer);
		SoftwareRendererAPI::SetCurrentViewport(0, 0, width, height);
	}

	Image SoftwareContext::ReadBackbuffer()
	{
		return m_Presented;
	}

}
