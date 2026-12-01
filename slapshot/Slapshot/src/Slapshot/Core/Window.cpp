#include "Slapshot/Core/Window.h"

#include "Platform/Headless/HeadlessWindow.h"
#ifdef SS_PLATFORM_MACOS_WINDOWING
	#include "Platform/macOS/MacWindow.h"
#endif

namespace Slapshot {

	Scope<Window> Window::Create(const WindowProps& props)
	{
		if (props.Headless)
			return CreateScope<HeadlessWindow>(props);

#ifdef SS_PLATFORM_MACOS_WINDOWING
		return CreateMacWindow(props);
#else
		SS_CORE_ERROR("This build has no windowing support; creating a headless window instead");
		return CreateScope<HeadlessWindow>(props);
#endif
	}

}
