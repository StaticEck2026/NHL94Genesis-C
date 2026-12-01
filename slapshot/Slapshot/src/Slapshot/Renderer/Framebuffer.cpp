#include "Slapshot/Renderer/Framebuffer.h"

#include "Platform/Software/SoftwareFramebuffer.h"
#include "Slapshot/Renderer/RendererAPI.h"
#ifdef SS_PLATFORM_MACOS_WINDOWING
	#include "Platform/Metal/MetalFramebuffer.h"
#endif

namespace Slapshot {

	Ref<Framebuffer> Framebuffer::Create(const FramebufferSpecification& spec)
	{
		switch (RendererAPI::GetAPI())
		{
			case RendererAPI::API::None:     SS_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return nullptr;
			case RendererAPI::API::Software: return CreateRef<SoftwareFramebuffer>(spec);
			case RendererAPI::API::Metal:
#ifdef SS_PLATFORM_MACOS_WINDOWING
				return CreateMetalFramebuffer(spec);
#else
				return nullptr;
#endif
		}

		SS_CORE_ASSERT(false, "Unknown RendererAPI!");
		return nullptr;
	}

}
