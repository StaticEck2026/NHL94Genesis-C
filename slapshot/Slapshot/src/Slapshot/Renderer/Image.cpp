#include "Slapshot/Renderer/Image.h"

#include "Slapshot/Core/FileSystem.h"

// stb is instantiated privately in this translation unit (static linkage) so it can never
// clash with another copy linked into the process.
#if defined(__GNUC__)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wunused-function"
	#pragma GCC diagnostic ignored "-Wsign-compare"
	#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
	#pragma GCC diagnostic ignored "-Wunused-parameter"
	#pragma GCC diagnostic ignored "-Wcast-qual"
	#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#if defined(__GNUC__)
	#pragma GCC diagnostic pop
#endif

#include <cstring>

namespace Slapshot {

	Image::Image(uint32_t width, uint32_t height, uint32_t rgba)
		: Width(width), Height(height), Pixels(static_cast<size_t>(width) * height * 4)
	{
		Fill(rgba);
	}

	uint32_t Image::GetPixel(uint32_t x, uint32_t y) const
	{
		if (x >= Width || y >= Height)
			return 0;
		uint32_t value;
		std::memcpy(&value, &Pixels[(static_cast<size_t>(y) * Width + x) * 4], 4);
		return value;
	}

	void Image::SetPixel(uint32_t x, uint32_t y, uint32_t rgba)
	{
		if (x >= Width || y >= Height)
			return;
		std::memcpy(&Pixels[(static_cast<size_t>(y) * Width + x) * 4], &rgba, 4);
	}

	void Image::Fill(uint32_t rgba)
	{
		for (size_t i = 0; i + 4 <= Pixels.size(); i += 4)
			std::memcpy(&Pixels[i], &rgba, 4);
	}

	std::optional<Image> Image::LoadFromFile(const std::filesystem::path& path)
	{
		auto data = FileSystem::ReadBinary(path);
		if (!data)
			return std::nullopt;
		return LoadFromMemory(*data);
	}

	std::optional<Image> Image::LoadFromMemory(std::span<const uint8_t> encoded)
	{
		// stb_image takes an int length; larger inputs cannot be valid images for this engine.
		if (encoded.empty() || encoded.size() > static_cast<size_t>(INT32_MAX))
			return std::nullopt;

		int width = 0, height = 0, channels = 0;
		stbi_uc* decoded = stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &width, &height, &channels, 4);
		if (!decoded)
			return std::nullopt;

		Image image;
		image.Width = static_cast<uint32_t>(width);
		image.Height = static_cast<uint32_t>(height);
		image.Pixels.assign(decoded, decoded + static_cast<size_t>(width) * height * 4);
		stbi_image_free(decoded);
		return image;
	}

	std::vector<uint8_t> Image::EncodePNG() const
	{
		std::vector<uint8_t> output;
		if (!IsValid())
			return output;

		auto write = [](void* context, void* data, int size)
		{
			auto* out = static_cast<std::vector<uint8_t>*>(context);
			const auto* bytes = static_cast<const uint8_t*>(data);
			out->insert(out->end(), bytes, bytes + size);
		};
		if (!stbi_write_png_to_func(write, &output, static_cast<int>(Width), static_cast<int>(Height), 4, Pixels.data(), static_cast<int>(Width * 4)))
			output.clear();
		return output;
	}

	bool Image::SavePNG(const std::filesystem::path& path) const
	{
		std::vector<uint8_t> encoded = EncodePNG();
		if (encoded.empty())
			return false;
		return FileSystem::WriteBinary(path, encoded);
	}

	uint64_t Image::Hash() const
	{
		uint64_t hash = 0xcbf29ce484222325ull;
		auto mix = [&hash](uint8_t byte)
		{
			hash ^= byte;
			hash *= 0x100000001b3ull;
		};
		for (int shift = 0; shift < 32; shift += 8)
		{
			mix(static_cast<uint8_t>(Width >> shift));
			mix(static_cast<uint8_t>(Height >> shift));
		}
		for (uint8_t byte : Pixels)
			mix(byte);
		return hash;
	}

}
