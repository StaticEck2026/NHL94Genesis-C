#pragma once

// Slapshot ships for macOS (Apple Silicon). Linux is supported for the headless
// platform only, so the engine core can be built and tested in CI containers.
#if defined(__APPLE__) || defined(__MACH__)
	#include <TargetConditionals.h>
	#if TARGET_OS_MAC == 1 && TARGET_OS_IPHONE == 0
		#define SS_PLATFORM_MACOS
	#else
		#error "Slapshot only supports macOS among Apple platforms!"
	#endif
#elif defined(__linux__)
	#define SS_PLATFORM_LINUX
#else
	#error "Unsupported platform!"
#endif
