#pragma once

#include "Slapshot/Renderer/PostProcess.h"

namespace Slapshot {

	enum class ScaleMode : uint8_t
	{
		// Largest whole-number multiple of the source that fits (never below 1x): crisp pixels.
		IntegerScale = 0,
		// Largest size that fits while keeping the aspect ratio.
		Fit,
		// Fills the target, ignoring the aspect ratio.
		Stretch
	};

	class ViewportScaler
	{
	public:
		// Where a `sourceWidth` x `sourceHeight` image should be drawn inside a target of the given
		// size in pixels (pass the Retina framebuffer size, not the window size in points).
		// `pixelAspectRatio` is the width of a source pixel relative to its height; 1 for square
		// pixels, 32/35 or 8/7 style values to reproduce a CRT's non-square pixels.
		static PixelRect Compute(uint32_t targetWidth, uint32_t targetHeight, uint32_t sourceWidth, uint32_t sourceHeight, ScaleMode mode, float pixelAspectRatio = 1.0f);
	};

}
