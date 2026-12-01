#pragma once

#include "Slapshot/Audio/AudioClip.h"
#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/Palette.h"
#include "Slapshot/Renderer/Texture.h"

#include <filesystem>
#include <optional>
#include <string>

namespace Slapshot {

	// Loads and caches assets by path. Paths are relative to the active project's asset directory
	// (or to the working directory when no project is active); relative paths may not leave it.
	// Every getter returns nullptr / nullopt on failure and logs the reason once.
	class AssetManager
	{
	public:
		// The file a relative asset path refers to, or nullopt when the path escapes the asset directory.
		[[nodiscard]] static std::optional<std::filesystem::path> ResolvePath(const std::string& assetPath);
		// The inverse: a path on disk as an asset path (generic separators), or nullopt when it is
		// outside the asset directory.
		[[nodiscard]] static std::optional<std::string> MakeAssetPath(const std::filesystem::path& path);

		static Ref<Texture2D> GetTexture(const std::string& assetPath, TextureFilter filter = TextureFilter::Nearest);
		// The image converted to palette indices using row `paletteRow` of `palette`.
		static Ref<Texture2D> GetIndexedTexture(const std::string& assetPath, const Ref<Palette>& palette, uint32_t paletteRow);
		static Ref<Palette> GetPalette(const std::string& assetPath);
		static Ref<AudioClip> GetAudioClip(const std::string& assetPath);
		[[nodiscard]] static std::optional<std::string> ReadText(const std::string& assetPath);

		// Forgets one cached asset (all kinds) so it is loaded again on next use.
		static void Invalidate(const std::string& assetPath);
		static void Clear();
	};

}
