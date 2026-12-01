#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Renderer/Image.h"

#include <filesystem>
#include <span>
#include <string>

namespace Slapshot {

	enum class ImageFormat : uint8_t
	{
		None = 0,
		R8,      // one byte per pixel; used for palette-indexed art
		RGBA8
	};

	enum class TextureFilter : uint8_t
	{
		Nearest = 0,
		Linear
	};

	enum class TextureWrap : uint8_t
	{
		ClampToEdge = 0,
		Repeat
	};

	struct TextureSpecification
	{
		uint32_t Width = 1;
		uint32_t Height = 1;
		ImageFormat Format = ImageFormat::RGBA8;
		// Pixel art is the default use, so textures are point-sampled unless asked otherwise.
		TextureFilter Filter = TextureFilter::Nearest;
		TextureWrap Wrap = TextureWrap::ClampToEdge;
	};

	class Texture
	{
	public:
		virtual ~Texture() = default;

		virtual const TextureSpecification& GetSpecification() const = 0;

		virtual uint32_t GetWidth() const = 0;
		virtual uint32_t GetHeight() const = 0;
		virtual uint64_t GetRendererID() const = 0;

		virtual const std::filesystem::path& GetPath() const = 0;

		// `data` must hold exactly Width * Height * bytes-per-pixel bytes, rows top to bottom.
		virtual void SetData(std::span<const uint8_t> data) = 0;
		virtual bool IsLoaded() const = 0;

		virtual bool operator==(const Texture& other) const = 0;
	};

	class Texture2D : public Texture
	{
	public:
		static Ref<Texture2D> Create(const TextureSpecification& specification);
		// Returns nullptr when the file cannot be read or decoded.
		static Ref<Texture2D> Create(const std::filesystem::path& path, TextureFilter filter = TextureFilter::Nearest);
		static Ref<Texture2D> Create(const Image& image, TextureFilter filter = TextureFilter::Nearest);

		static uint32_t GetBytesPerPixel(ImageFormat format);
	};

}
