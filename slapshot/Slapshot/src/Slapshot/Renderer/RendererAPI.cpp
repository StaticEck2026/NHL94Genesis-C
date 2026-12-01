#include "Slapshot/Renderer/RendererAPI.h"

#include "Platform/Software/SoftwareRendererAPI.h"
#ifdef SS_PLATFORM_MACOS_WINDOWING
	#include "Platform/Metal/MetalRendererAPI.h"
#endif

namespace Slapshot {

	RendererAPI::API RendererAPI::s_API = RendererAPI::API::Software;

	Scope<RendererAPI> RendererAPI::Create()
	{
		switch (s_API)
		{
			case RendererAPI::API::None:     SS_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return nullptr;
			case RendererAPI::API::Software: return CreateScope<SoftwareRendererAPI>();
			case RendererAPI::API::Metal:
#ifdef SS_PLATFORM_MACOS_WINDOWING
				return CreateMetalRendererAPI();
#else
				SS_CORE_ERROR("The Metal renderer is not available in this build");
				return nullptr;
#endif
		}

		SS_CORE_ASSERT(false, "Unknown RendererAPI!");
		return nullptr;
	}

}
