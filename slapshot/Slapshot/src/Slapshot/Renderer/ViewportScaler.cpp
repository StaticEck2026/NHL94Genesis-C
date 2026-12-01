#include "Slapshot/Renderer/ViewportScaler.h"

#include <algorithm>
#include <cmath>

namespace Slapshot {

	PixelRect ViewportScaler::Compute(uint32_t targetWidth, uint32_t targetHeight, uint32_t sourceWidth, uint32_t sourceHeight, ScaleMode mode, float pixelAspectRatio)
	{
		if (targetWidth == 0 || targetHeight == 0 || sourceWidth == 0 || sourceHeight == 0)
			return {};
		if (!(pixelAspectRatio > 0.0f) || !std::isfinite(pixelAspectRatio))
			pixelAspectRatio = 1.0f;

		if (mode == ScaleMode::Stretch)
			return { 0, 0, targetWidth, targetHeight };

		// Size of the source once its pixels are made square.
		float displayWidth = static_cast<float>(sourceWidth) * pixelAspectRatio;
		float displayHeight = static_cast<float>(sourceHeight);
		float scale = std::min(static_cast<float>(targetWidth) / displayWidth, static_cast<float>(targetHeight) / displayHeight);
		if (mode == ScaleMode::IntegerScale)
			scale = std::max(1.0f, std::floor(scale));

		PixelRect rect;
		rect.Width = std::max(1u, static_cast<uint32_t>(std::lround(displayWidth * scale)));
		rect.Height = std::max(1u, static_cast<uint32_t>(std::lround(displayHeight * scale)));
		// Centre; floor division keeps the image on whole pixels (negative when it overflows the target).
		rect.X = static_cast<int32_t>(std::floor((static_cast<float>(targetWidth) - static_cast<float>(rect.Width)) * 0.5f));
		rect.Y = static_cast<int32_t>(std::floor((static_cast<float>(targetHeight) - static_cast<float>(rect.Height)) * 0.5f));
		return rect;
	}

}
