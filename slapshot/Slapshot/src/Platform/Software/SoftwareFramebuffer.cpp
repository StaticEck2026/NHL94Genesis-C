#include "Platform/Software/SoftwareFramebuffer.h"

#include "Platform/Software/SoftwareRendererAPI.h"

#include <algorithm>

namespace Slapshot {

	SoftwareFramebuffer::SoftwareFramebuffer(const FramebufferSpecification& spec)
		: m_Specification(spec)
	{
		Invalidate();
	}

	SoftwareFramebuffer::~SoftwareFramebuffer()
	{
		// Never leave the rasterizer pointing at freed storage.
		SoftwareRendererAPI::UnbindTargetIfBound(&m_Color->GetImage());
	}

	void SoftwareFramebuffer::Invalidate()
	{
		TextureSpecification textureSpec;
		textureSpec.Width = m_Specification.Width;
		textureSpec.Height = m_Specification.Height;
		textureSpec.Format = ImageFormat::RGBA8;
		textureSpec.Filter = m_Specification.Filter;

		if (m_Color)
			m_Color->Resize(m_Specification.Width, m_Specification.Height);
		else
			m_Color = CreateRef<SoftwareTexture2D>(textureSpec);

		m_EntityIDs.assign(static_cast<size_t>(m_Specification.Width) * m_Specification.Height, -1);
	}

	void SoftwareFramebuffer::Bind()
	{
		SoftwareRendererAPI::BindTarget({ &m_Color->GetImage(), &m_EntityIDs });
		SoftwareRendererAPI::SetCurrentViewport(0, 0, m_Specification.Width, m_Specification.Height);
	}

	void SoftwareFramebuffer::Unbind()
	{
		SoftwareRendererAPI::UnbindTargetIfBound(&m_Color->GetImage());
	}

	void SoftwareFramebuffer::Resize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0 || width > MaxSize || height > MaxSize)
		{
			SS_CORE_WARN("Attempted to resize framebuffer to {}, {}", width, height);
			return;
		}
		if (width == m_Specification.Width && height == m_Specification.Height)
			return;

		m_Specification.Width = width;
		m_Specification.Height = height;
		Invalidate();
	}

	int SoftwareFramebuffer::ReadEntityID(int x, int y)
	{
		if (x < 0 || y < 0 || x >= static_cast<int>(m_Specification.Width) || y >= static_cast<int>(m_Specification.Height))
			return -1;
		return m_EntityIDs[static_cast<size_t>(y) * m_Specification.Width + static_cast<size_t>(x)];
	}

	void SoftwareFramebuffer::ClearEntityIDs(int value)
	{
		std::fill(m_EntityIDs.begin(), m_EntityIDs.end(), value);
	}

	Image SoftwareFramebuffer::ReadColor()
	{
		return m_Color->GetImage();
	}

}
