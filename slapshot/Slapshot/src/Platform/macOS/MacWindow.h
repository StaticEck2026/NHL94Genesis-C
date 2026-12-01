#pragma once

#include "Slapshot/Core/Window.h"

// macOS window (GLFW with no client API; drawing goes through Metal or the software renderer
// presented with Metal). Only built when SS_PLATFORM_MACOS_WINDOWING is defined.
namespace Slapshot {

	Scope<Window> CreateMacWindow(const WindowProps& props);

}
