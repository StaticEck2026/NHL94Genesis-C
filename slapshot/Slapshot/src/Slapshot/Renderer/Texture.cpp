#include "Slapshot/Renderer/Texture.h"

#include "Platform/Software/SoftwareTexture.h"
#include "Slapshot/Renderer/RendererAPI.h"
#ifdef SS_PLATFORM_MACOS_WINDOWING
	#include "Platform/Metal/MetalTexture.h"
#endif

namespace Slapshot {

	uint32_t Texture2D::GetBytesPerPixel(ImageFormat format)
	{
		switch (format)
		{
			case ImageFormat::None:  return 0;
			case ImageFormat::R8:    return 1;
			case ImageFormat::RGBA8: return 4;
		}
		return 0;
	}

	Ref<Texture2D> Texture2D::Create(const TextureSpecification& specification)
	{
		switch (RendererAPI::GetAPI())
		{
			case RendererAPI::API::None:     SS_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return nullptr;
			case RendererAPI::API::Software: return CreateRef<SoftwareTexture2D>(specification);
			case RendererAPI::API::Metal:
#ifdef SS_PLATFORM_MACOS_WINDOWING
				return CreateMetalTexture2D(specification);
#else
				return nullptr;
#endif
		}

		SS_CORE_ASSERT(false, "Unknown RendererAPI!");
		return nullptr;
	}

	Ref<Texture2D> Texture2D::Create(const Image& image, TextureFilter filter)
	{
		if (!image.IsValid())
			return nullptr;

		TextureSpecification specification;
		specification.Width = image.Width;
		specification.Height = image.Height;
		specification.Format = ImageFormat::RGBA8;
		specification.Filter = filter;

		Ref<Texture2D> texture = Create(specification);
		if (texture)
			texture->SetData(image.Pixels);
		return texture;
	}

	Ref<Texture2D> Texture2D::Create(const std::filesystem::path& path, TextureFilter filter)
	{
		auto image = Image::LoadFromFile(path);
		if (!image)
		{
			SS_CORE_ERROR("Could not load texture '{}'", path.string());
			return nullptr;
		}
		return Create(*image, filter);
	}

}
