#pragma once

#include "Slapshot/Renderer/RendererAPI.h"

namespace Slapshot {

	// The Metal renderer. Only built when SS_PLATFORM_MACOS_WINDOWING is defined.
	Scope<RendererAPI> CreateMetalRendererAPI();

}
