#include "ImGui/SoftwareImGuiBackend.h"

#include "Slapshot/Core/Application.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/Events/KeyEvent.h"
#include "Slapshot/Events/MouseEvent.h"
#include "Slapshot/Renderer/RenderCommand.h"

#include <cstring>
#include <vector>

namespace Slapshot {

	namespace {

		ImGuiKey ToImGuiKey(KeyCode key)
		{
			if (key >= Key::A && key <= Key::Z)
				return static_cast<ImGuiKey>(ImGuiKey_A + (key - Key::A));
			if (key >= Key::D0 && key <= Key::D9)
				return static_cast<ImGuiKey>(ImGuiKey_0 + (key - Key::D0));
			if (key >= Key::F1 && key <= Key::F12)
				return static_cast<ImGuiKey>(ImGuiKey_F1 + (key - Key::F1));
			switch (key)
			{
				case Key::Tab:          return ImGuiKey_Tab;
				case Key::Left:         return ImGuiKey_LeftArrow;
				case Key::Right:        return ImGuiKey_RightArrow;
				case Key::Up:           return ImGuiKey_UpArrow;
				case Key::Down:         return ImGuiKey_DownArrow;
				case Key::PageUp:       return ImGuiKey_PageUp;
				case Key::PageDown:     return ImGuiKey_PageDown;
				case Key::Home:         return ImGuiKey_Home;
				case Key::End:          return ImGuiKey_End;
				case Key::Insert:       return ImGuiKey_Insert;
				case Key::Delete:       return ImGuiKey_Delete;
				case Key::Backspace:    return ImGuiKey_Backspace;
				case Key::Space:        return ImGuiKey_Space;
				case Key::Enter:        return ImGuiKey_Enter;
				case Key::Escape:       return ImGuiKey_Escape;
				case Key::LeftControl:  return ImGuiKey_LeftCtrl;
				case Key::LeftShift:    return ImGuiKey_LeftShift;
				case Key::LeftAlt:      return ImGuiKey_LeftAlt;
				case Key::LeftSuper:    return ImGuiKey_LeftSuper;
				case Key::RightControl: return ImGuiKey_RightCtrl;
				case Key::RightShift:   return ImGuiKey_RightShift;
				case Key::RightAlt:     return ImGuiKey_RightAlt;
				case Key::RightSuper:   return ImGuiKey_RightSuper;
				default:                return ImGuiKey_None;
			}
		}

		void UpdateModifiers(ImGuiIO& io)
		{
			io.AddKeyEvent(ImGuiMod_Ctrl, Input::IsKeyPressed(Key::LeftControl) || Input::IsKeyPressed(Key::RightControl));
			io.AddKeyEvent(ImGuiMod_Shift, Input::IsKeyPressed(Key::LeftShift) || Input::IsKeyPressed(Key::RightShift));
			io.AddKeyEvent(ImGuiMod_Alt, Input::IsKeyPressed(Key::LeftAlt) || Input::IsKeyPressed(Key::RightAlt));
			io.AddKeyEvent(ImGuiMod_Super, Input::IsKeyPressed(Key::LeftSuper) || Input::IsKeyPressed(Key::RightSuper));
		}

	}

	SoftwareImGuiBackend::SoftwareImGuiBackend()
	{
		ImGuiIO& io = ImGui::GetIO();
		io.BackendRendererName = "slapshot_software";
		io.BackendPlatformName = "slapshot";
		// Indices are copied to 32 bits, so large meshes are fine.
		io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;

		unsigned char* pixels = nullptr;
		int width = 0, height = 0;
		io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
		TextureSpecification specification;
		specification.Width = static_cast<uint32_t>(width);
		specification.Height = static_cast<uint32_t>(height);
		specification.Format = ImageFormat::RGBA8;
		specification.Filter = TextureFilter::Nearest;
		m_FontTexture = Texture2D::Create(specification);
		m_FontTexture->SetData(std::span<const uint8_t>(pixels, static_cast<size_t>(width) * height * 4));
		io.Fonts->SetTexID(GetTextureID(m_FontTexture));
	}

	SoftwareImGuiBackend::~SoftwareImGuiBackend()
	{
		ImGui::GetIO().Fonts->SetTexID(nullptr);
	}

	ImTextureID SoftwareImGuiBackend::GetTextureID(const Ref<Texture2D>& texture)
	{
		if (!texture)
			return nullptr;
		if (texture != m_FontTexture)
			m_FrameTextures.push_back(texture);
		return reinterpret_cast<ImTextureID>(texture.get());
	}

	void SoftwareImGuiBackend::NewFrame(float deltaSeconds)
	{
		ImGuiIO& io = ImGui::GetIO();
		Window& window = Application::Get().GetWindow();
		io.DisplaySize = ImVec2(static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
		float scale = window.GetContentScale();
		io.DisplayFramebufferScale = ImVec2(scale, scale);
		io.DeltaTime = deltaSeconds > 0.0f ? deltaSeconds : 1.0f / 60.0f;
	}

	void SoftwareImGuiBackend::OnEvent(Event& event)
	{
		ImGuiIO& io = ImGui::GetIO();
		EventDispatcher dispatcher(event);
		dispatcher.Dispatch<MouseMovedEvent>([&io](MouseMovedEvent& e)
		{
			io.AddMousePosEvent(e.GetX(), e.GetY());
			return false;
		});
		dispatcher.Dispatch<MouseButtonPressedEvent>([&io](MouseButtonPressedEvent& e)
		{
			if (e.GetMouseButton() < ImGuiMouseButton_COUNT)
				io.AddMouseButtonEvent(e.GetMouseButton(), true);
			return false;
		});
		dispatcher.Dispatch<MouseButtonReleasedEvent>([&io](MouseButtonReleasedEvent& e)
		{
			if (e.GetMouseButton() < ImGuiMouseButton_COUNT)
				io.AddMouseButtonEvent(e.GetMouseButton(), false);
			return false;
		});
		dispatcher.Dispatch<MouseScrolledEvent>([&io](MouseScrolledEvent& e)
		{
			io.AddMouseWheelEvent(e.GetXOffset(), e.GetYOffset());
			return false;
		});
		dispatcher.Dispatch<KeyPressedEvent>([&io](KeyPressedEvent& e)
		{
			UpdateModifiers(io);
			io.AddKeyEvent(ToImGuiKey(e.GetKeyCode()), true);
			return false;
		});
		dispatcher.Dispatch<KeyReleasedEvent>([&io](KeyReleasedEvent& e)
		{
			UpdateModifiers(io);
			io.AddKeyEvent(ToImGuiKey(e.GetKeyCode()), false);
			return false;
		});
		dispatcher.Dispatch<KeyTypedEvent>([&io](KeyTypedEvent& e)
		{
			io.AddInputCharacter(e.GetCodepoint());
			return false;
		});
	}

	void SoftwareImGuiBackend::Render(ImDrawData* drawData)
	{
		if (!drawData || drawData->DisplaySize.x <= 0.0f || drawData->DisplaySize.y <= 0.0f)
		{
			m_FrameTextures.clear();
			return;
		}

		ImVec2 origin = drawData->DisplayPos;
		ImVec2 scale = drawData->FramebufferScale;
		std::vector<UIVertex> vertices;
		std::vector<uint32_t> indices;

		for (int list = 0; list < drawData->CmdListsCount; list++)
		{
			const ImDrawList* drawList = drawData->CmdLists[list];
			vertices.resize(static_cast<size_t>(drawList->VtxBuffer.Size));
			for (int i = 0; i < drawList->VtxBuffer.Size; i++)
			{
				const ImDrawVert& source = drawList->VtxBuffer[i];
				vertices[static_cast<size_t>(i)] = {
					{ (source.pos.x - origin.x) * scale.x, (source.pos.y - origin.y) * scale.y },
					{ source.uv.x, source.uv.y },
					source.col
				};
			}

			for (const ImDrawCmd& drawCommand : drawList->CmdBuffer)
			{
				if (drawCommand.UserCallback)
				{
					if (drawCommand.UserCallback != ImDrawCallback_ResetRenderState)
						drawCommand.UserCallback(drawList, &drawCommand);
					continue;
				}

				indices.resize(drawCommand.ElemCount);
				for (unsigned int i = 0; i < drawCommand.ElemCount; i++)
					indices[i] = drawList->IdxBuffer[static_cast<int>(drawCommand.IdxOffset + i)] + drawCommand.VtxOffset;

				UIDrawCommand command;
				command.Vertices = vertices;
				command.Indices = indices;
				command.ClipRect = {
					(drawCommand.ClipRect.x - origin.x) * scale.x, (drawCommand.ClipRect.y - origin.y) * scale.y,
					(drawCommand.ClipRect.z - origin.x) * scale.x, (drawCommand.ClipRect.w - origin.y) * scale.y
				};

				// The id is the texture's address; find the reference that keeps it alive.
				Texture2D* raw = reinterpret_cast<Texture2D*>(drawCommand.GetTexID());
				if (raw == m_FontTexture.get())
					command.Texture = m_FontTexture;
				for (const Ref<Texture2D>& texture : m_FrameTextures)
				{
					if (texture.get() == raw)
						command.Texture = texture;
				}
				RenderCommand::DrawUI(command);
			}
		}
		m_FrameTextures.clear();
	}

#ifndef SS_PLATFORM_MACOS_WINDOWING
	Scope<ImGuiBackend> ImGuiBackend::Create(void* nativeWindow)
	{
		(void)nativeWindow;
		return CreateScope<SoftwareImGuiBackend>();
	}
#endif

}
