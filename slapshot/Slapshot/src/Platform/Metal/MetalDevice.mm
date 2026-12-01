#include "Platform/Metal/MetalDevice.h"

#include "Slapshot/Core/Base.h"

#include <cstring>

namespace Slapshot {

	MetalDevice& MetalDevice::Get()
	{
		static MetalDevice s_Device;
		return s_Device;
	}

	MetalDevice::MetalDevice()
	{
		m_Device = MTLCreateSystemDefaultDevice();
		SS_CORE_VERIFY(m_Device != nil, "This Mac has no Metal device");
		m_Queue = [m_Device newCommandQueue];
		m_Target.IsBackbuffer = true;
	}

	id<MTLCommandBuffer> MetalDevice::GetCommandBuffer()
	{
		if (!m_CommandBuffer)
			m_CommandBuffer = [m_Queue commandBuffer];
		return m_CommandBuffer;
	}

	id<CAMetalDrawable> MetalDevice::AcquireDrawable()
	{
		if (!m_Drawable && m_Layer)
			m_Drawable = [m_Layer nextDrawable];
		return m_Drawable;
	}

	const MetalTarget& MetalDevice::GetCurrentTarget()
	{
		if (m_Target.IsBackbuffer)
		{
			id<CAMetalDrawable> drawable = AcquireDrawable();
			m_Target.Color = drawable ? drawable.texture : nil;
		}
		return m_Target;
	}

	glm::uvec2 MetalDevice::GetTargetSize()
	{
		const MetalTarget& target = GetCurrentTarget();
		if (!target.Color)
			return { 0, 0 };
		return { static_cast<uint32_t>(target.Color.width), static_cast<uint32_t>(target.Color.height) };
	}

	void MetalDevice::BindTarget(const MetalTarget& target)
	{
		EndEncoder();
		m_Stack.push_back({ m_Target, m_Viewport });
		m_Target = target;
		m_Viewport = { 0.0, 0.0, static_cast<double>(target.Color.width), static_cast<double>(target.Color.height), 0.0, 1.0 };
		m_ClearPending = false;
	}

	void MetalDevice::UnbindTarget(id<MTLTexture> color)
	{
		if (m_Target.Color == color && !m_Target.IsBackbuffer)
		{
			EndEncoder();
			if (m_Stack.empty())
			{
				m_Target = MetalTarget{};
				m_Target.IsBackbuffer = true;
			}
			else
			{
				m_Target = m_Stack.back().Target;
				m_Viewport = m_Stack.back().Viewport;
				m_Stack.pop_back();
			}
			m_ClearPending = false;
		}
		for (Binding& binding : m_Stack)
		{
			if (binding.Target.Color == color)
			{
				binding.Target = MetalTarget{};
				binding.Target.IsBackbuffer = true;
			}
		}
	}

	void MetalDevice::SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
	{
		m_Viewport = { static_cast<double>(x), static_cast<double>(y), static_cast<double>(width), static_cast<double>(height), 0.0, 1.0 };
		if (m_Encoder)
			[m_Encoder setViewport:m_Viewport];
	}

	void MetalDevice::RequestClear(const glm::vec4& color)
	{
		EndEncoder();
		m_ClearPending = true;
		m_ClearColor = color;
	}

	id<MTLRenderCommandEncoder> MetalDevice::GetEncoder()
	{
		if (m_Encoder)
			return m_Encoder;

		const MetalTarget& target = GetCurrentTarget();
		if (!target.Color)
			return nil;

		MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
		pass.colorAttachments[0].texture = target.Color;
		pass.colorAttachments[0].loadAction = m_ClearPending ? MTLLoadActionClear : MTLLoadActionLoad;
		pass.colorAttachments[0].clearColor = MTLClearColorMake(m_ClearColor.r, m_ClearColor.g, m_ClearColor.b, m_ClearColor.a);
		pass.colorAttachments[0].storeAction = MTLStoreActionStore;
		if (target.EntityIDs)
		{
			pass.colorAttachments[1].texture = target.EntityIDs;
			pass.colorAttachments[1].loadAction = m_ClearPending ? MTLLoadActionClear : MTLLoadActionLoad;
			pass.colorAttachments[1].clearColor = MTLClearColorMake(-1.0, 0.0, 0.0, 0.0);
			pass.colorAttachments[1].storeAction = MTLStoreActionStore;
		}
		m_ClearPending = false;

		m_Encoder = [GetCommandBuffer() renderCommandEncoderWithDescriptor:pass];
		if (m_Viewport.width <= 0.0 || m_Viewport.height <= 0.0)
			m_Viewport = { 0.0, 0.0, static_cast<double>(target.Color.width), static_cast<double>(target.Color.height), 0.0, 1.0 };
		[m_Encoder setViewport:m_Viewport];
		return m_Encoder;
	}

	void MetalDevice::EndEncoder()
	{
		if (m_Encoder)
		{
			[m_Encoder endEncoding];
			m_Encoder = nil;
		}
		else if (m_ClearPending && GetCurrentTarget().Color)
		{
			// A clear with nothing drawn after it still has to happen.
			GetEncoder();
			[m_Encoder endEncoding];
			m_Encoder = nil;
		}
	}

	void MetalDevice::Present()
	{
		EndEncoder();
		id<CAMetalDrawable> drawable = m_Drawable;
		if (drawable)
		{
			// Keep a copy of the frame for screenshots.
			id<MTLTexture> source = drawable.texture;
			if (!m_LastFrame || m_LastFrame.width != source.width || m_LastFrame.height != source.height)
			{
				MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:source.pixelFormat
					width:source.width height:source.height mipmapped:NO];
				descriptor.storageMode = MTLStorageModePrivate;
				descriptor.usage = MTLTextureUsageShaderRead;
				m_LastFrame = [m_Device newTextureWithDescriptor:descriptor];
			}
			id<MTLBlitCommandEncoder> blit = [GetCommandBuffer() blitCommandEncoder];
			[blit copyFromTexture:source toTexture:m_LastFrame];
			[blit endEncoding];
			[GetCommandBuffer() presentDrawable:drawable];
		}
		if (m_CommandBuffer)
			[m_CommandBuffer commit];
		m_CommandBuffer = nil;
		m_Drawable = nil;
		if (m_Target.IsBackbuffer)
			m_Target.Color = nil;
	}

	void MetalDevice::Flush()
	{
		EndEncoder();
		if (!m_CommandBuffer)
			return;
		[m_CommandBuffer commit];
		[m_CommandBuffer waitUntilCompleted];
		m_CommandBuffer = nil;
	}

	Image MetalDevice::ReadTexture(id<MTLTexture> texture, bool bgra)
	{
		if (!texture)
			return {};
		NSUInteger width = texture.width, height = texture.height;
		NSUInteger bytesPerRow = width * 4;
		id<MTLBuffer> buffer = [m_Device newBufferWithLength:bytesPerRow * height options:MTLResourceStorageModeShared];
		id<MTLBlitCommandEncoder> blit = [GetCommandBuffer() blitCommandEncoder];
		[blit copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(width, height, 1)
			toBuffer:buffer destinationOffset:0 destinationBytesPerRow:bytesPerRow destinationBytesPerImage:bytesPerRow * height];
		[blit endEncoding];
		Flush();

		Image image(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
		std::memcpy(image.Pixels.data(), buffer.contents, image.Pixels.size());
		if (bgra)
		{
			for (size_t i = 0; i < image.Pixels.size(); i += 4)
				std::swap(image.Pixels[i], image.Pixels[i + 2]);
		}
		return image;
	}

	Image MetalDevice::ReadLastFrame()
	{
		EndEncoder();
		return ReadTexture(m_LastFrame, true);
	}

	int32_t MetalDevice::ReadEntityID(id<MTLTexture> texture, uint32_t x, uint32_t y)
	{
		EndEncoder();
		id<MTLBuffer> buffer = [m_Device newBufferWithLength:4 options:MTLResourceStorageModeShared];
		id<MTLBlitCommandEncoder> blit = [GetCommandBuffer() blitCommandEncoder];
		[blit copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(x, y, 0) sourceSize:MTLSizeMake(1, 1, 1)
			toBuffer:buffer destinationOffset:0 destinationBytesPerRow:4 destinationBytesPerImage:4];
		[blit endEncoding];
		Flush();
		int32_t value;
		std::memcpy(&value, buffer.contents, 4);
		return value;
	}

}
