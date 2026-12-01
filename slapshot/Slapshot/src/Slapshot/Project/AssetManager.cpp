#include "Slapshot/Project/AssetManager.h"

#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Renderer/Image.h"

#include <unordered_map>
#include <unordered_set>

namespace Slapshot {

	namespace {

		struct AssetCache
		{
			std::unordered_map<std::string, Ref<Texture2D>> Textures;
			std::unordered_map<std::string, Ref<Texture2D>> IndexedTextures;
			std::unordered_map<std::string, Ref<Palette>> Palettes;
			std::unordered_map<std::string, Ref<AudioClip>> AudioClips;
			// Assets that already failed to load, so the error is logged once, not every frame.
			std::unordered_set<std::string> Failed;
		};

		AssetCache& GetCache()
		{
			static AssetCache s_Cache;
			return s_Cache;
		}

		std::filesystem::path GetRoot()
		{
			if (Project::GetActive())
				return Project::GetAssetDirectory();
			std::error_code error;
			return std::filesystem::current_path(error);
		}

		bool HasFailed(const std::string& key)
		{
			return GetCache().Failed.contains(key);
		}

		void MarkFailed(const std::string& key)
		{
			GetCache().Failed.insert(key);
		}

	}

	std::optional<std::filesystem::path> AssetManager::ResolvePath(const std::string& assetPath)
	{
		if (assetPath.empty())
			return std::nullopt;

		std::filesystem::path path(assetPath);
		// Absolute paths are how user-supplied files outside the project (a ROM, for instance) are named.
		if (path.is_absolute())
			return path;

		std::filesystem::path root = GetRoot();
		std::filesystem::path resolved = root / path;
		if (!FileSystem::IsInside(resolved, root))
		{
			SS_CORE_ERROR("Asset path '{}' points outside the asset directory", assetPath);
			return std::nullopt;
		}
		return resolved;
	}

	std::optional<std::string> AssetManager::MakeAssetPath(const std::filesystem::path& path)
	{
		std::filesystem::path root = GetRoot();
		if (!FileSystem::IsInside(path, root))
			return std::nullopt;

		std::error_code error;
		std::filesystem::path relative = std::filesystem::relative(std::filesystem::weakly_canonical(path, error), std::filesystem::weakly_canonical(root, error), error);
		if (error)
			return std::nullopt;
		return relative.generic_string();
	}

	Ref<Texture2D> AssetManager::GetTexture(const std::string& assetPath, TextureFilter filter)
	{
		std::string key = assetPath + (filter == TextureFilter::Linear ? "|linear" : "|nearest");
		AssetCache& cache = GetCache();
		if (auto it = cache.Textures.find(key); it != cache.Textures.end())
			return it->second;
		if (HasFailed(key))
			return nullptr;

		Ref<Texture2D> texture;
		if (auto path = ResolvePath(assetPath))
			texture = Texture2D::Create(*path, filter);
		if (!texture)
		{
			MarkFailed(key);
			return nullptr;
		}

		cache.Textures[key] = texture;
		return texture;
	}

	Ref<Texture2D> AssetManager::GetIndexedTexture(const std::string& assetPath, const Ref<Palette>& palette, uint32_t paletteRow)
	{
		if (!palette)
			return nullptr;

		// The indices depend on which palette row the image was matched against.
		std::string key = std::format("{}|{}|{}", assetPath, static_cast<const void*>(palette.get()), paletteRow);
		AssetCache& cache = GetCache();
		if (auto it = cache.IndexedTextures.find(key); it != cache.IndexedTextures.end())
			return it->second;
		if (HasFailed(key))
			return nullptr;

		Ref<Texture2D> texture;
		if (auto path = ResolvePath(assetPath))
		{
			if (auto image = Image::LoadFromFile(*path))
			{
				std::vector<uint8_t> indices = palette->IndexImage(*image, paletteRow);
				if (!indices.empty())
				{
					TextureSpecification specification;
					specification.Width = image->Width;
					specification.Height = image->Height;
					specification.Format = ImageFormat::R8;
					texture = Texture2D::Create(specification);
					if (texture)
						texture->SetData(indices);
				}
			}
			else
			{
				SS_CORE_ERROR("Could not load image '{}'", path->string());
			}
		}

		if (!texture)
		{
			MarkFailed(key);
			return nullptr;
		}

		cache.IndexedTextures[key] = texture;
		return texture;
	}

	Ref<Palette> AssetManager::GetPalette(const std::string& assetPath)
	{
		AssetCache& cache = GetCache();
		if (auto it = cache.Palettes.find(assetPath); it != cache.Palettes.end())
			return it->second;
		if (HasFailed(assetPath))
			return nullptr;

		Ref<Palette> palette;
		if (auto path = ResolvePath(assetPath))
			palette = Palette::LoadFromFile(*path);
		if (!palette)
		{
			MarkFailed(assetPath);
			return nullptr;
		}

		cache.Palettes[assetPath] = palette;
		return palette;
	}

	Ref<AudioClip> AssetManager::GetAudioClip(const std::string& assetPath)
	{
		AssetCache& cache = GetCache();
		if (auto it = cache.AudioClips.find(assetPath); it != cache.AudioClips.end())
			return it->second;
		if (HasFailed(assetPath))
			return nullptr;

		Ref<AudioClip> clip;
		if (auto path = ResolvePath(assetPath))
			clip = AudioClip::LoadFromFile(*path);
		if (!clip)
		{
			MarkFailed(assetPath);
			return nullptr;
		}

		cache.AudioClips[assetPath] = clip;
		return clip;
	}

	std::optional<std::string> AssetManager::ReadText(const std::string& assetPath)
	{
		auto path = ResolvePath(assetPath);
		if (!path)
			return std::nullopt;
		return FileSystem::ReadText(*path);
	}

	void AssetManager::Invalidate(const std::string& assetPath)
	{
		AssetCache& cache = GetCache();
		auto matches = [&](const std::string& key) { return key == assetPath || key.starts_with(assetPath + "|"); };
		std::erase_if(cache.Textures, [&](const auto& entry) { return matches(entry.first); });
		std::erase_if(cache.IndexedTextures, [&](const auto& entry) { return matches(entry.first); });
		std::erase_if(cache.Palettes, [&](const auto& entry) { return matches(entry.first); });
		std::erase_if(cache.AudioClips, [&](const auto& entry) { return matches(entry.first); });
		std::erase_if(cache.Failed, [&](const std::string& key) { return matches(key); });
	}

	void AssetManager::Clear()
	{
		GetCache() = AssetCache{};
	}

}
