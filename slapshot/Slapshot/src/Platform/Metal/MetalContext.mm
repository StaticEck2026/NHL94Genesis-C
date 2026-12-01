#include "Platform/Metal/MetalContext.h"

#include "Platform/Metal/MetalDevice.h"

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#import <Cocoa/Cocoa.h>

namespace Slapshot {

	namespace {

		// Draws a CPU image to the window (the software renderer on macOS).
		const char* c_PresentShader = R"METAL(
#include <metal_stdlib>
using namespace metal;
struct Varyings { float4 Position [[position]]; float2 UV; };
vertex Varyings PresentVertex(uint id [[vertex_id]])
{
	float2 corner = float2((id << 1) & 2, id & 2);
	Varyings out;
	out.Position = float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	out.UV = corner;
	return out;
}
fragment float4 PresentImage(Varyings in [[stage_in]], texture2d<float> image [[texture(0)]])
{
	constexpr sampler nearest(filter::nearest, address::clamp_to_edge);
	return image.sample(nearest, in.UV);
}
)METAL";

	}

	struct MetalContext::Impl
	{
		GLFWwindow* Window = nullptr;
		CAMetalLayer* Layer = nil;
		bool PresenterOnly = false;
		id<MTLRenderPipelineState> PresentPipeline = nil;
		id<MTLTexture> PresentTexture = nil;
	};

	MetalContext::MetalContext(GLFWwindow* window)
		: m_Impl(CreateScope<Impl>())
	{
		m_Impl->Window = window;
		NSWindow* nativeWindow = glfwGetCocoaWindow(window);
		m_Impl->Layer = [CAMetalLayer layer];
		m_Impl->Layer.device = MetalDevice::Get().GetDevice();
		m_Impl->Layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
		// Not framebuffer-only: frames are copied for screenshots.
		m_Impl->Layer.framebufferOnly = NO;
		m_Impl->Layer.contentsScale = nativeWindow.backingScaleFactor;
		nativeWindow.contentView.layer = m_Impl->Layer;
		nativeWindow.contentView.wantsLayer = YES;

		int width = 0, height = 0;
		glfwGetFramebufferSize(window, &width, &height);
		m_Impl->Layer.drawableSize = CGSizeMake(width, height);
	}

	MetalContext::~MetalContext()
	{
		if (!m_Impl->PresenterOnly && MetalDevice::Get().GetLayer() == m_Impl->Layer)
			MetalDevice::Get().SetLayer(nil);
	}

	void MetalContext::Init()
	{
		MetalDevice::Get().SetLayer(m_Impl->Layer);
	}

	void MetalContext::InitPresenterOnly()
	{
		m_Impl->PresenterOnly = true;
		id<MTLDevice> device = MetalDevice::Get().GetDevice();
		NSError* error = nil;
		id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:c_PresentShader] options:nil error:&error];
		SS_CORE_VERIFY(library != nil, "The presentation shader did not compile");
		MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
		descriptor.vertexFunction = [library newFunctionWithName:@"PresentVertex"];
		descriptor.fragmentFunction = [library newFunctionWithName:@"PresentImage"];
		descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
		m_Impl->PresentPipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
		SS_CORE_VERIFY(m_Impl->PresentPipeline != nil, "Could not create the presentation pipeline");
	}

	void MetalContext::SwapBuffers()
	{
		MetalDevice::Get().Present();
	}

	void MetalContext::Resize(uint32_t width, uint32_t height)
	{
		if (width > 0 && height > 0)
			m_Impl->Layer.drawableSize = CGSizeMake(width, height);
	}

	Image MetalContext::ReadBackbuffer()
	{
		return MetalDevice::Get().ReadLastFrame();
	}

	void MetalContext::SetVSync(bool enabled)
	{
		m_Impl->Layer.displaySyncEnabled = enabled ? YES : NO;
	}

	void MetalContext::PresentImage(const Image& image)
	{
		if (!image.IsValid())
			return;
		@autoreleasepool
		{
			id<MTLDevice> device = MetalDevice::Get().GetDevice();
			if (!m_Impl->PresentTexture || m_Impl->PresentTexture.width != image.Width || m_Impl->PresentTexture.height != image.Height)
			{
				MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
					width:image.Width height:image.Height mipmapped:NO];
				m_Impl->PresentTexture = [device newTextureWithDescriptor:descriptor];
			}
			[m_Impl->PresentTexture replaceRegion:MTLRegionMake2D(0, 0, image.Width, image.Height) mipmapLevel:0 withBytes:image.Pixels.data() bytesPerRow:image.Width * 4];

			id<CAMetalDrawable> drawable = [m_Impl->Layer nextDrawable];
			if (!drawable)
				return;
			id<MTLCommandBuffer> commandBuffer = [MetalDevice::Get().GetQueue() commandBuffer];
			MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
			pass.colorAttachments[0].texture = drawable.texture;
			pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
			pass.colorAttachments[0].storeAction = MTLStoreActionStore;
			id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
			[encoder setRenderPipelineState:m_Impl->PresentPipeline];
			[encoder setFragmentTexture:m_Impl->PresentTexture atIndex:0];
			[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
			[encoder endEncoding];
			[commandBuffer presentDrawable:drawable];
			[commandBuffer commit];
			// The texture is rewritten next frame: wait so the GPU never reads a half-written one.
			[commandBuffer waitUntilCompleted];
		}
	}

}
