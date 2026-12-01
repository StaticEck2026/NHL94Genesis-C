#include "Platform/Metal/MetalRendererAPI.h"

#include "Platform/Metal/MetalDevice.h"
#include "Platform/Metal/MetalObjects.h"
#include "Platform/Metal/MetalShaders.h"
#include "Slapshot/Renderer/PostProcess.h"

#include <cmath>
#include <cstddef>
#include <map>
#include <tuple>
#include <vector>

namespace Slapshot {

	namespace {

		struct TextureFlags
		{
			uint32_t Linear[16];
			uint32_t Repeat[16];
			uint32_t Indexed[16];
		};

		struct PostUniforms
		{
			uint32_t CRTEnabled;
			float ScanlineIntensity;
			float MaskIntensity;
			float Vignette;
			uint32_t BloomEnabled;
			float BloomIntensity;
			uint32_t Linear;
			float SourceHeight;
		};

		// Matches BloomUniforms in MetalShaders.h (float2 is 8-byte aligned there).
		struct BloomUniforms
		{
			float Threshold;
			float Padding;
			float Direction[2];
			int32_t HalfSize;
			float Weights[33];
		};

		enum class Program : uint8_t
		{
			Quad, Circle, UI
		};

		class MetalRendererAPI : public RendererAPI
		{
		public:
			void Init() override
			{
				id<MTLDevice> device = MetalDevice::Get().GetDevice();
				NSError* error = nil;
				m_Library = [device newLibraryWithSource:[NSString stringWithUTF8String:MetalShaders::Source] options:nil error:&error];
				SS_CORE_VERIFY(m_Library != nil, "The Metal shaders did not compile: {}", error ? error.localizedDescription.UTF8String : "unknown error");

				// A 1x1 white texture fills unused texture slots and untextured UI.
				TextureSpecification specification;
				m_White = CreateRef<MetalTexture2D>(specification);
				const uint8_t white[4] = { 255, 255, 255, 255 };
				m_White->SetData(white);
			}

			void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) override
			{
				MetalDevice::Get().SetViewport(x, y, width, height);
			}

			void SetClearColor(const glm::vec4& color) override
			{
				m_ClearColor = color;
			}

			void Clear() override
			{
				MetalDevice::Get().RequestClear(m_ClearColor);
			}

			void DrawQuads(const QuadBatch& batch) override
			{
				if (batch.Vertices.size() < 4)
					return;
				MetalDevice& device = MetalDevice::Get();
				id<MTLRenderCommandEncoder> encoder = device.GetEncoder();
				if (!encoder)
					return;

				[encoder setRenderPipelineState:GetPipeline(Program::Quad)];
				[encoder setVertexBytes:&batch.ViewProjection length:sizeof(glm::mat4) atIndex:1];

				TextureFlags flags{};
				for (uint32_t slot = 0; slot < RendererAPI::MaxTextureSlots; slot++)
				{
					Texture2D* texture = slot < batch.Textures.size() && batch.Textures[slot] ? batch.Textures[slot].get() : m_White.get();
					const TextureSpecification& specification = texture->GetSpecification();
					flags.Linear[slot] = specification.Filter == TextureFilter::Linear;
					flags.Repeat[slot] = specification.Wrap == TextureWrap::Repeat;
					flags.Indexed[slot] = specification.Format == ImageFormat::R8;
					[encoder setFragmentTexture:static_cast<MetalTexture2D*>(texture)->GetTexture() atIndex:slot];
				}
				[encoder setFragmentTexture:batch.Palette ? static_cast<MetalTexture2D*>(batch.Palette.get())->GetTexture() : m_White->GetTexture() atIndex:16];
				[encoder setFragmentBytes:&flags length:sizeof(flags) atIndex:0];

				DrawIndexedQuads(encoder, batch.Vertices.data(), batch.Vertices.size(), sizeof(QuadVertex));
			}

			void DrawCircles(const CircleBatch& batch) override
			{
				if (batch.Vertices.size() < 4)
					return;
				id<MTLRenderCommandEncoder> encoder = MetalDevice::Get().GetEncoder();
				if (!encoder)
					return;
				[encoder setRenderPipelineState:GetPipeline(Program::Circle)];
				[encoder setVertexBytes:&batch.ViewProjection length:sizeof(glm::mat4) atIndex:1];
				DrawIndexedQuads(encoder, batch.Vertices.data(), batch.Vertices.size(), sizeof(CircleVertex));
			}

			void DrawLines(const LineBatch& batch) override
			{
				// Lines become quads on the CPU, as the software renderer draws them: square caps,
				// `Width` pixels wide, drawn with the quad program.
				MetalDevice& device = MetalDevice::Get();
				glm::uvec2 size = device.GetTargetSize();
				if (size.x == 0 || batch.Vertices.size() < 2)
					return;

				glm::mat4 inverse = glm::inverse(batch.ViewProjection);
				float halfWidth = std::max(batch.Width, 1.0f) * 0.5f;
				std::vector<QuadVertex> quads;
				quads.reserve(batch.Vertices.size() * 2);
				auto toPixels = [&](const glm::vec3& position)
				{
					glm::vec4 clip = batch.ViewProjection * glm::vec4(position, 1.0f);
					return glm::vec2((clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(size.x), (clip.y / clip.w * 0.5f + 0.5f) * static_cast<float>(size.y));
				};
				auto toWorld = [&](const glm::vec2& pixels)
				{
					glm::vec4 clip(pixels.x / static_cast<float>(size.x) * 2.0f - 1.0f, pixels.y / static_cast<float>(size.y) * 2.0f - 1.0f, 0.0f, 1.0f);
					glm::vec4 world = inverse * clip;
					return glm::vec3(world) / world.w;
				};

				for (size_t i = 0; i + 1 < batch.Vertices.size(); i += 2)
				{
					const LineVertex& start = batch.Vertices[i];
					const LineVertex& end = batch.Vertices[i + 1];
					glm::vec2 a = toPixels(start.Position), b = toPixels(end.Position);
					glm::vec2 direction = b - a;
					float length = glm::length(direction);
					direction = length > 1.0e-6f ? direction / length : glm::vec2(1.0f, 0.0f);
					glm::vec2 normal = glm::vec2(-direction.y, direction.x) * halfWidth;
					glm::vec2 cap = direction * halfWidth;
					const glm::vec2 corners[4] = { a - cap + normal, b + cap + normal, b + cap - normal, a - cap - normal };
					const glm::vec4 colors[4] = { start.Color, end.Color, end.Color, start.Color };
					for (int corner = 0; corner < 4; corner++)
						quads.push_back({ toWorld(corners[corner]), colors[corner], { 0.0f, 0.0f }, 0.0f, -1.0f, start.EntityID });
				}

				QuadBatch quadBatch;
				quadBatch.Vertices = quads;
				quadBatch.ViewProjection = batch.ViewProjection;
				DrawQuads(quadBatch);
			}

			void DrawUI(const UIDrawCommand& command) override
			{
				MetalDevice& device = MetalDevice::Get();
				id<MTLRenderCommandEncoder> encoder = device.GetEncoder();
				glm::uvec2 size = device.GetTargetSize();
				if (!encoder || size.x == 0 || command.Indices.empty())
					return;

				int64_t minX = std::clamp<int64_t>(static_cast<int64_t>(std::floor(command.ClipRect.x)), 0, size.x);
				int64_t minY = std::clamp<int64_t>(static_cast<int64_t>(std::floor(command.ClipRect.y)), 0, size.y);
				int64_t maxX = std::clamp<int64_t>(static_cast<int64_t>(std::ceil(command.ClipRect.z)), 0, size.x);
				int64_t maxY = std::clamp<int64_t>(static_cast<int64_t>(std::ceil(command.ClipRect.w)), 0, size.y);
				if (minX >= maxX || minY >= maxY)
					return;

				[encoder setRenderPipelineState:GetPipeline(Program::UI)];
				MTLScissorRect scissor = { static_cast<NSUInteger>(minX), static_cast<NSUInteger>(minY), static_cast<NSUInteger>(maxX - minX), static_cast<NSUInteger>(maxY - minY) };
				[encoder setScissorRect:scissor];
				float targetSize[2] = { static_cast<float>(size.x), static_cast<float>(size.y) };
				[encoder setVertexBytes:targetSize length:sizeof(targetSize) atIndex:1];
				Texture2D* texture = command.Texture ? command.Texture.get() : m_White.get();
				[encoder setFragmentTexture:static_cast<MetalTexture2D*>(texture)->GetTexture() atIndex:0];

				id<MTLBuffer> vertices = [device.GetDevice() newBufferWithBytes:command.Vertices.data() length:command.Vertices.size_bytes() options:MTLResourceStorageModeShared];
				id<MTLBuffer> indices = [device.GetDevice() newBufferWithBytes:command.Indices.data() length:command.Indices.size_bytes() options:MTLResourceStorageModeShared];
				[encoder setVertexBuffer:vertices offset:0 atIndex:0];
				[encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:command.Indices.size() indexType:MTLIndexTypeUInt32 indexBuffer:indices indexBufferOffset:0];
				[encoder setScissorRect:{ 0, 0, size.x, size.y }];
			}

			void Blit(const Ref<Texture2D>& source, const PixelRect& rect, TextureFilter filter, const PostProcessSettings& settings) override
			{
				MetalDevice& device = MetalDevice::Get();
				glm::uvec2 size = device.GetTargetSize();
				if (!source || rect.Width == 0 || rect.Height == 0 || size.x == 0)
					return;
				id<MTLTexture> sourceTexture = static_cast<MetalTexture2D*>(source.get())->GetTexture();

				id<MTLTexture> bloom = settings.BloomEnabled ? RenderBloom(sourceTexture, settings) : m_White->GetTexture();

				id<MTLRenderCommandEncoder> encoder = device.GetEncoder();
				if (!encoder)
					return;
				[encoder setRenderPipelineState:GetFullscreenPipeline(device.GetCurrentTarget().Color.pixelFormat, false)];
				[encoder setViewport:{ static_cast<double>(rect.X), static_cast<double>(rect.Y), static_cast<double>(rect.Width), static_cast<double>(rect.Height), 0.0, 1.0 }];
				int64_t minX = std::clamp<int64_t>(rect.X, 0, size.x), minY = std::clamp<int64_t>(rect.Y, 0, size.y);
				int64_t maxX = std::clamp<int64_t>(static_cast<int64_t>(rect.X) + rect.Width, 0, size.x);
				int64_t maxY = std::clamp<int64_t>(static_cast<int64_t>(rect.Y) + rect.Height, 0, size.y);
				if (minX >= maxX || minY >= maxY)
					return;
				[encoder setScissorRect:{ static_cast<NSUInteger>(minX), static_cast<NSUInteger>(minY), static_cast<NSUInteger>(maxX - minX), static_cast<NSUInteger>(maxY - minY) }];

				PostUniforms uniforms = { settings.CRTEnabled, settings.ScanlineIntensity, settings.MaskIntensity, settings.Vignette,
					settings.BloomEnabled, settings.BloomIntensity, filter == TextureFilter::Linear, static_cast<float>(sourceTexture.height) };
				[encoder setFragmentTexture:sourceTexture atIndex:0];
				[encoder setFragmentTexture:bloom atIndex:1];
				[encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
				[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
				[encoder setScissorRect:{ 0, 0, size.x, size.y }];
			}
		private:
			void DrawIndexedQuads(id<MTLRenderCommandEncoder> encoder, const void* vertices, size_t vertexCount, size_t stride)
			{
				id<MTLDevice> device = MetalDevice::Get().GetDevice();
				size_t quadCount = vertexCount / 4;
				EnsureQuadIndices(quadCount);
				id<MTLBuffer> buffer = [device newBufferWithBytes:vertices length:quadCount * 4 * stride options:MTLResourceStorageModeShared];
				[encoder setVertexBuffer:buffer offset:0 atIndex:0];
				[encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:quadCount * 6 indexType:MTLIndexTypeUInt32 indexBuffer:m_QuadIndices indexBufferOffset:0];
			}

			void EnsureQuadIndices(size_t quadCount)
			{
				if (m_QuadIndexCapacity >= quadCount)
					return;
				size_t capacity = std::max<size_t>(quadCount, 20000);
				std::vector<uint32_t> indices(capacity * 6);
				for (size_t quad = 0; quad < capacity; quad++)
				{
					uint32_t base = static_cast<uint32_t>(quad * 4);
					const uint32_t pattern[6] = { base, base + 1, base + 2, base + 2, base + 3, base };
					std::copy(std::begin(pattern), std::end(pattern), indices.begin() + static_cast<ptrdiff_t>(quad * 6));
				}
				m_QuadIndices = [MetalDevice::Get().GetDevice() newBufferWithBytes:indices.data() length:indices.size() * sizeof(uint32_t) options:MTLResourceStorageModeShared];
				m_QuadIndexCapacity = capacity;
			}

			MTLVertexDescriptor* MakeVertexDescriptor(Program program)
			{
				MTLVertexDescriptor* descriptor = [MTLVertexDescriptor vertexDescriptor];
				auto attribute = [&](NSUInteger index, MTLVertexFormat format, size_t offset)
				{
					descriptor.attributes[index].format = format;
					descriptor.attributes[index].offset = offset;
					descriptor.attributes[index].bufferIndex = 0;
				};
				switch (program)
				{
					case Program::Quad:
						attribute(0, MTLVertexFormatFloat3, offsetof(QuadVertex, Position));
						attribute(1, MTLVertexFormatFloat4, offsetof(QuadVertex, Color));
						attribute(2, MTLVertexFormatFloat2, offsetof(QuadVertex, TexCoord));
						attribute(3, MTLVertexFormatFloat, offsetof(QuadVertex, TexIndex));
						attribute(4, MTLVertexFormatFloat, offsetof(QuadVertex, PaletteRow));
						attribute(5, MTLVertexFormatInt, offsetof(QuadVertex, EntityID));
						descriptor.layouts[0].stride = sizeof(QuadVertex);
						break;
					case Program::Circle:
						attribute(0, MTLVertexFormatFloat3, offsetof(CircleVertex, WorldPosition));
						attribute(1, MTLVertexFormatFloat3, offsetof(CircleVertex, LocalPosition));
						attribute(2, MTLVertexFormatFloat4, offsetof(CircleVertex, Color));
						attribute(3, MTLVertexFormatFloat, offsetof(CircleVertex, Thickness));
						attribute(4, MTLVertexFormatFloat, offsetof(CircleVertex, Fade));
						attribute(5, MTLVertexFormatInt, offsetof(CircleVertex, EntityID));
						descriptor.layouts[0].stride = sizeof(CircleVertex);
						break;
					case Program::UI:
						attribute(0, MTLVertexFormatFloat2, offsetof(UIVertex, Position));
						attribute(1, MTLVertexFormatFloat2, offsetof(UIVertex, TexCoord));
						attribute(2, MTLVertexFormatUChar4, offsetof(UIVertex, Color));
						descriptor.layouts[0].stride = sizeof(UIVertex);
						break;
				}
				return descriptor;
			}

			static void SetStraightAlphaBlending(MTLRenderPipelineColorAttachmentDescriptor* attachment)
			{
				attachment.blendingEnabled = YES;
				attachment.rgbBlendOperation = MTLBlendOperationAdd;
				attachment.alphaBlendOperation = MTLBlendOperationAdd;
				attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
				attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
				attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
				attachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
			}

			// One pipeline per program, colour format and whether the target has an id attachment.
			id<MTLRenderPipelineState> GetPipeline(Program program)
			{
				const MetalTarget& target = MetalDevice::Get().GetCurrentTarget();
				MTLPixelFormat format = target.Color.pixelFormat;
				bool withID = target.EntityIDs != nil;
				auto key = std::make_tuple(static_cast<int>(program), static_cast<NSUInteger>(format), withID);
				if (auto it = m_Pipelines.find(key); it != m_Pipelines.end())
					return it->second;

				static const char* vertexNames[] = { "QuadVertex", "CircleVertex", "UIVertex" };
				static const char* fragmentNames[] = { "QuadFragment", "CircleFragment", "UIFragment" };
				NSString* fragmentName = [NSString stringWithFormat:@"%s%s", fragmentNames[static_cast<int>(program)], withID ? "WithID" : ""];

				MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
				descriptor.vertexFunction = [m_Library newFunctionWithName:[NSString stringWithUTF8String:vertexNames[static_cast<int>(program)]]];
				descriptor.fragmentFunction = [m_Library newFunctionWithName:fragmentName];
				descriptor.vertexDescriptor = MakeVertexDescriptor(program);
				descriptor.colorAttachments[0].pixelFormat = format;
				SetStraightAlphaBlending(descriptor.colorAttachments[0]);
				if (withID)
				{
					descriptor.colorAttachments[1].pixelFormat = MTLPixelFormatR32Sint;
					descriptor.colorAttachments[1].blendingEnabled = NO;
				}

				NSError* error = nil;
				id<MTLRenderPipelineState> pipeline = [MetalDevice::Get().GetDevice() newRenderPipelineStateWithDescriptor:descriptor error:&error];
				SS_CORE_VERIFY(pipeline != nil, "Could not create a Metal pipeline: {}", error ? error.localizedDescription.UTF8String : "unknown error");
				m_Pipelines[key] = pipeline;
				return pipeline;
			}

			// Full-screen passes: the final presentation into `format`, or a bloom step.
			id<MTLRenderPipelineState> GetFullscreenPipeline(MTLPixelFormat format, bool bloom)
			{
				auto key = std::make_pair(static_cast<NSUInteger>(format), bloom);
				if (auto it = m_PresentPipelines.find(key); it != m_PresentPipelines.end())
					return it->second;
				MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
				descriptor.vertexFunction = [m_Library newFunctionWithName:@"FullscreenVertex"];
				descriptor.fragmentFunction = [m_Library newFunctionWithName:bloom ? @"BloomFragment" : @"PresentFragment"];
				descriptor.colorAttachments[0].pixelFormat = format;
				NSError* error = nil;
				id<MTLRenderPipelineState> pipeline = [MetalDevice::Get().GetDevice() newRenderPipelineStateWithDescriptor:descriptor error:&error];
				SS_CORE_VERIFY(pipeline != nil, "Could not create a Metal pipeline: {}", error ? error.localizedDescription.UTF8String : "unknown error");
				m_PresentPipelines[key] = pipeline;
				return pipeline;
			}

			// Bright pass and separable Gaussian blur into float textures the size of the source
			// (the same three steps as PostProcess::ExtractBloom).
			id<MTLTexture> RenderBloom(id<MTLTexture> source, const PostProcessSettings& settings)
			{
				MetalDevice& device = MetalDevice::Get();
				auto makeTarget = [&](id<MTLTexture>& texture)
				{
					if (texture && texture.width == source.width && texture.height == source.height)
						return;
					MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
						width:source.width height:source.height mipmapped:NO];
					descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
					descriptor.storageMode = MTLStorageModePrivate;
					texture = [device.GetDevice() newTextureWithDescriptor:descriptor];
				};
				makeTarget(m_BloomA);
				makeTarget(m_BloomB);

				float sigma = std::max(settings.BloomRadius, 0.01f);
				int32_t halfSize = std::clamp(static_cast<int32_t>(std::ceil(sigma * 2.0f)), 1, 16);
				BloomUniforms uniforms{};
				uniforms.Threshold = settings.BloomThreshold;
				uniforms.HalfSize = halfSize;
				float sum = 0.0f;
				for (int32_t i = -halfSize; i <= halfSize; i++)
				{
					uniforms.Weights[i + halfSize] = std::exp(-static_cast<float>(i * i) / (2.0f * sigma * sigma));
					sum += uniforms.Weights[i + halfSize];
				}
				for (int32_t i = 0; i < halfSize * 2 + 1; i++)
					uniforms.Weights[i] /= sum;

				struct Pass { id<MTLTexture> Input; id<MTLTexture> Output; float X, Y; };
				const Pass passes[] = { { source, m_BloomA, 0.0f, 0.0f }, { m_BloomA, m_BloomB, 1.0f, 0.0f }, { m_BloomB, m_BloomA, 0.0f, 1.0f } };
				device.EndEncoder();
				for (const Pass& pass : passes)
				{
					MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
					descriptor.colorAttachments[0].texture = pass.Output;
					descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
					descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
					id<MTLRenderCommandEncoder> encoder = [device.GetCommandBuffer() renderCommandEncoderWithDescriptor:descriptor];
					[encoder setRenderPipelineState:GetFullscreenPipeline(MTLPixelFormatRGBA16Float, true)];
					uniforms.Direction[0] = pass.X;
					uniforms.Direction[1] = pass.Y;
					[encoder setFragmentTexture:pass.Input atIndex:0];
					[encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
					[encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
					[encoder endEncoding];
				}
				return m_BloomA;
			}
		private:
			id<MTLLibrary> m_Library = nil;
			Ref<MetalTexture2D> m_White;
			glm::vec4 m_ClearColor{ 0.0f, 0.0f, 0.0f, 1.0f };
			id<MTLBuffer> m_QuadIndices = nil;
			size_t m_QuadIndexCapacity = 0;
			std::map<std::tuple<int, NSUInteger, bool>, id<MTLRenderPipelineState>> m_Pipelines;
			std::map<std::pair<NSUInteger, bool>, id<MTLRenderPipelineState>> m_PresentPipelines;
			id<MTLTexture> m_BloomA = nil;
			id<MTLTexture> m_BloomB = nil;
		};

	}

	Scope<RendererAPI> CreateMetalRendererAPI()
	{
		return CreateScope<MetalRendererAPI>();
	}

}
