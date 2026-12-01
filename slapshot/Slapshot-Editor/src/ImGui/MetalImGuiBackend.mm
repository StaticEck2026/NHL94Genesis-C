// Dear ImGui on macOS: GLFW for input, Metal for drawing (ImGui's own back ends). Without a
// window (headless) or with the software renderer, the software back end is used instead.
#include "ImGui/ImGuiBackend.h"
#include "ImGui/SoftwareImGuiBackend.h"

#include "Platform/Metal/MetalDevice.h"
#include "Platform/Metal/MetalObjects.h"
#include "Slapshot/Renderer/RendererAPI.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <imgui_impl_glfw.h>
#include <imgui_impl_metal.h>

#include <vector>

namespace Slapshot {

	namespace {

		class MetalImGuiBackend : public ImGuiBackend
		{
		public:
			explicit MetalImGuiBackend(GLFWwindow* window)
			{
				// Installs GLFW callbacks that chain to the window's own, so the engine still
				// receives every event.
				ImGui_ImplGlfw_InitForOther(window, true);
				ImGui_ImplMetal_Init(MetalDevice::Get().GetDevice());
			}

			~MetalImGuiBackend() override
			{
				ImGui_ImplMetal_Shutdown();
				ImGui_ImplGlfw_Shutdown();
			}

			void NewFrame(float deltaSeconds) override
			{
				(void)deltaSeconds;
				ImGui_ImplMetal_NewFrame(MakePass());
				ImGui_ImplGlfw_NewFrame();
			}

			void Render(ImDrawData* drawData) override
			{
				MetalDevice& device = MetalDevice::Get();
				MTLRenderPassDescriptor* pass = MakePass();
				if (pass)
				{
					device.EndEncoder();
					id<MTLCommandBuffer> commandBuffer = device.GetCommandBuffer();
					id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
					ImGui_ImplMetal_RenderDrawData(drawData, commandBuffer, encoder);
					[encoder endEncoding];
				}
				m_FrameTextures.clear();
			}

			void OnEvent(Event& event) override
			{
				// Input reaches ImGui through its GLFW back end.
				(void)event;
			}

			ImTextureID GetTextureID(const Ref<Texture2D>& texture) override
			{
				if (!texture)
					return nullptr;
				m_FrameTextures.push_back(texture);
				return (__bridge void*)static_cast<MetalTexture2D*>(texture.get())->GetTexture();
			}
		private:
			// The window's drawable, keeping what the frame has drawn so far.
			MTLRenderPassDescriptor* MakePass()
			{
				MetalDevice& device = MetalDevice::Get();
				device.EndEncoder();
				const MetalTarget& target = device.GetCurrentTarget();
				if (!target.Color)
					return nil;
				MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
				pass.colorAttachments[0].texture = target.Color;
				pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
				pass.colorAttachments[0].storeAction = MTLStoreActionStore;
				return pass;
			}
		private:
			std::vector<Ref<Texture2D>> m_FrameTextures;
		};

	}

	Scope<ImGuiBackend> ImGuiBackend::Create(void* nativeWindow)
	{
		if (nativeWindow && RendererAPI::GetAPI() == RendererAPI::API::Metal)
			return CreateScope<MetalImGuiBackend>(static_cast<GLFWwindow*>(nativeWindow));
		return CreateScope<SoftwareImGuiBackend>();
	}

}
