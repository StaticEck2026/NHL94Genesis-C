#pragma once

#include "Slapshot/Renderer/Framebuffer.h"

namespace Slapshot {

	Ref<Framebuffer> CreateMetalFramebuffer(const FramebufferSpecification& specification);

}
