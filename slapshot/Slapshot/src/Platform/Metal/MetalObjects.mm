#include "Platform/Metal/MetalObjects.h"

#include "Platform/Metal/MetalFramebuffer.h"
#include "Platform/Metal/MetalTexture.h"

#include <atomic>

namespace Slapshot {

	namespace {

		std::atomic<uint64_t> s_NextRendererID{ 1 };

	}

	MetalTexture2D::MetalTexture2D(const TextureSpecification& specification)
		: m_Specification(specification), m_RendererID(s_NextRendererID++)
	{
		Resize(specification.Width, specification.Height, false);
	}

	void MetalTexture2D::Resize(uint32_t width, uint32_t height, bool renderTarget)
	{
		m_Specification.Width = std::max(width, 1u);
		m_Specification.Height = std::max(height, 1u);
		// Indexed textures are R8Unorm so they share the float texture array with RGBA ones;
		// the shader turns the value back into an index.
		MTLPixelFormat format = m_Specification.Format == ImageFormat::R8 ? MTLPixelFormatR8Unorm : MTLPixelFormatRGBA8Unorm;
		MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
			width:m_Specification.Width height:m_Specification.Height mipmapped:NO];
		descriptor.usage = MTLTextureUsageShaderRead | (renderTarget ? MTLTextureUsageRenderTarget : 0);
		descriptor.storageMode = renderTarget ? MTLStorageModePrivate : MTLStorageModeShared;
		m_Texture = [MetalDevice::Get().GetDevice() newTextureWithDescriptor:descriptor];
	}

	void MetalTexture2D::SetData(std::span<const uint8_t> data)
	{
		uint32_t bytesPerPixel = Texture2D::GetBytesPerPixel(m_Specification.Format);
		size_t expected = static_cast<size_t>(m_Specification.Width) * m_Specification.Height * bytesPerPixel;
		if (data.size() != expected)
		{
			SS_CORE_ERROR("Texture data is {} bytes but the texture needs {}", data.size(), expected);
			return;
		}
		if (m_Texture.storageMode == MTLStorageModePrivate)
		{
			SS_CORE_ERROR("Render-target textures cannot be written from the CPU");
			return;
		}
		// Earlier draws in flight may still read the old contents. Rather than wait for them, give
		// the new contents a new texture: command buffers keep the old one alive until they finish.
		if (m_IsLoaded)
			Resize(m_Specification.Width, m_Specification.Height, false);
		[m_Texture replaceRegion:MTLRegionMake2D(0, 0, m_Specification.Width, m_Specification.Height) mipmapLevel:0
			withBytes:data.data() bytesPerRow:m_Specification.Width * bytesPerPixel];
		m_IsLoaded = true;
	}

	MetalFramebuffer::MetalFramebuffer(const FramebufferSpecification& specification)
		: m_Specification(specification)
	{
		TextureSpecification textureSpecification;
		textureSpecification.Width = specification.Width;
		textureSpecification.Height = specification.Height;
		textureSpecification.Filter = specification.Filter;
		m_Color = CreateRef<MetalTexture2D>(textureSpecification);
		Invalidate();
	}

	MetalFramebuffer::~MetalFramebuffer()
	{
		MetalDevice::Get().UnbindTarget(m_Color->GetTexture());
	}

	void MetalFramebuffer::Invalidate()
	{
		MetalDevice::Get().UnbindTarget(m_Color->GetTexture());
		m_Color->Resize(m_Specification.Width, m_Specification.Height, true);
		MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Sint
			width:std::max(m_Specification.Width, 1u) height:std::max(m_Specification.Height, 1u) mipmapped:NO];
		descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		descriptor.storageMode = MTLStorageModePrivate;
		m_EntityIDs = [MetalDevice::Get().GetDevice() newTextureWithDescriptor:descriptor];
	}

	void MetalFramebuffer::Bind()
	{
		MetalDevice::Get().BindTarget({ m_Color->GetTexture(), m_EntityIDs, false });
	}

	void MetalFramebuffer::Unbind()
	{
		MetalDevice::Get().UnbindTarget(m_Color->GetTexture());
	}

	void MetalFramebuffer::Resize(uint32_t width, uint32_t height)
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

	int MetalFramebuffer::ReadEntityID(int x, int y)
	{
		if (x < 0 || y < 0 || x >= static_cast<int>(m_Specification.Width) || y >= static_cast<int>(m_Specification.Height))
			return -1;
		return MetalDevice::Get().ReadEntityID(m_EntityIDs, static_cast<uint32_t>(x), static_cast<uint32_t>(y));
	}

	void MetalFramebuffer::ClearEntityIDs(int value)
	{
		// Draw a clear of the id attachment only: a render pass that loads colour and clears ids.
		MetalDevice& device = MetalDevice::Get();
		device.EndEncoder();
		MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
		pass.colorAttachments[0].texture = m_EntityIDs;
		pass.colorAttachments[0].loadAction = MTLLoadActionClear;
		pass.colorAttachments[0].clearColor = MTLClearColorMake(static_cast<double>(value), 0.0, 0.0, 0.0);
		pass.colorAttachments[0].storeAction = MTLStoreActionStore;
		id<MTLRenderCommandEncoder> encoder = [device.GetCommandBuffer() renderCommandEncoderWithDescriptor:pass];
		[encoder endEncoding];
	}

	Image MetalFramebuffer::ReadColor()
	{
		return MetalDevice::Get().ReadTexture(m_Color->GetTexture(), false);
	}

	Ref<Texture2D> CreateMetalTexture2D(const TextureSpecification& specification)
	{
		return CreateRef<MetalTexture2D>(specification);
	}

	Ref<Framebuffer> CreateMetalFramebuffer(const FramebufferSpecification& specification)
	{
		return CreateRef<MetalFramebuffer>(specification);
	}

}
