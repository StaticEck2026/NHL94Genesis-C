#include "Platform/macOS/MacWindow.h"

#include "Platform/Metal/MetalContext.h"
#include "Platform/Software/SoftwareContext.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/Events/ApplicationEvent.h"
#include "Slapshot/Events/GamepadEvent.h"
#include "Slapshot/Events/KeyEvent.h"
#include "Slapshot/Events/MouseEvent.h"
#include "Slapshot/Renderer/RendererAPI.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <array>

namespace Slapshot {

	namespace {

		uint8_t s_WindowCount = 0;

		void OnGLFWError(int error, const char* description)
		{
			SS_CORE_ERROR("GLFW error ({}): {}", error, description);
		}

		class MacWindow : public Window
		{
		public:
			MacWindow(const WindowProps& props)
			{
				m_Data.Title = props.Title;
				m_Data.Width = props.Width;
				m_Data.Height = props.Height;
				m_Data.VSync = props.VSync;

				if (s_WindowCount == 0)
				{
					glfwSetErrorCallback(OnGLFWError);
					int success = glfwInit();
					SS_CORE_VERIFY(success, "Could not initialize GLFW");
				}

				glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
				glfwWindowHint(GLFW_RESIZABLE, props.Resizable ? GLFW_TRUE : GLFW_FALSE);
				glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
				m_Window = glfwCreateWindow(static_cast<int>(props.Width), static_cast<int>(props.Height), m_Data.Title.c_str(), nullptr, nullptr);
				SS_CORE_VERIFY(m_Window != nullptr, "Could not create the window");
				++s_WindowCount;

				// The Metal renderer draws with the GPU; the software renderer draws into memory and
				// the Metal presenter shows the result.
				if (RendererAPI::GetAPI() == RendererAPI::API::Metal)
					m_MetalContext = CreateScope<MetalContext>(m_Window);
				else
					m_SoftwareContext = CreateScope<SoftwareContext>(GetFramebufferWidth(), GetFramebufferHeight());
				if (m_MetalContext)
					m_MetalContext->Init();
				else
				{
					m_SoftwareContext->Init();
					m_Presenter = CreateScope<MetalContext>(m_Window);
					m_Presenter->InitPresenterOnly();
				}
				SetVSync(props.VSync);

				glfwSetWindowUserPointer(m_Window, &m_Data);
				InstallCallbacks();
			}

			~MacWindow() override
			{
				m_MetalContext.reset();
				m_Presenter.reset();
				m_SoftwareContext.reset();
				glfwDestroyWindow(m_Window);
				if (--s_WindowCount == 0)
					glfwTerminate();
			}

			void OnUpdate() override
			{
				glfwPollEvents();
				PollGamepads();
				if (m_MetalContext)
				{
					m_MetalContext->SwapBuffers();
				}
				else
				{
					m_SoftwareContext->SwapBuffers();
					m_Presenter->PresentImage(m_SoftwareContext->ReadBackbuffer());
				}
			}

			uint32_t GetWidth() const override { return m_Data.Width; }
			uint32_t GetHeight() const override { return m_Data.Height; }

			uint32_t GetFramebufferWidth() const override
			{
				int width = 0, height = 0;
				glfwGetFramebufferSize(m_Window, &width, &height);
				return static_cast<uint32_t>(width);
			}

			uint32_t GetFramebufferHeight() const override
			{
				int width = 0, height = 0;
				glfwGetFramebufferSize(m_Window, &width, &height);
				return static_cast<uint32_t>(height);
			}

			float GetContentScale() const override
			{
				float x = 1.0f, y = 1.0f;
				glfwGetWindowContentScale(m_Window, &x, &y);
				return x;
			}

			void SetEventCallback(const EventCallbackFn& callback) override { m_Data.EventCallback = callback; }

			void SetVSync(bool enabled) override
			{
				m_Data.VSync = enabled;
				if (m_MetalContext)
					m_MetalContext->SetVSync(enabled);
				if (m_Presenter)
					m_Presenter->SetVSync(enabled);
			}

			bool IsVSync() const override { return m_Data.VSync; }
			void SetTitle(const std::string& title) override
			{
				m_Data.Title = title;
				glfwSetWindowTitle(m_Window, title.c_str());
			}

			void* GetNativeWindow() const override { return m_Window; }

			Image ReadBackbuffer() override
			{
				return m_MetalContext ? m_MetalContext->ReadBackbuffer() : m_SoftwareContext->ReadBackbuffer();
			}
		private:
			struct WindowData
			{
				std::string Title;
				uint32_t Width, Height;
				bool VSync;
				EventCallbackFn EventCallback;
				MacWindow* Self = nullptr;
			};

			void Emit(Event& event)
			{
				if (m_Data.EventCallback)
					m_Data.EventCallback(event);
			}

			void InstallCallbacks()
			{
				m_Data.Self = this;

				glfwSetWindowSizeCallback(m_Window, [](GLFWwindow* window, int width, int height)
				{
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					data.Width = static_cast<uint32_t>(width);
					data.Height = static_cast<uint32_t>(height);
					uint32_t framebufferWidth = data.Self->GetFramebufferWidth(), framebufferHeight = data.Self->GetFramebufferHeight();
					if (data.Self->m_MetalContext)
						data.Self->m_MetalContext->Resize(framebufferWidth, framebufferHeight);
					if (data.Self->m_SoftwareContext)
						data.Self->m_SoftwareContext->Resize(framebufferWidth, framebufferHeight);
					WindowResizeEvent event(data.Width, data.Height);
					data.Self->Emit(event);
				});

				glfwSetWindowCloseCallback(m_Window, [](GLFWwindow* window)
				{
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					WindowCloseEvent event;
					data.Self->Emit(event);
				});

				glfwSetWindowFocusCallback(m_Window, [](GLFWwindow* window, int focused)
				{
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					if (focused)
					{
						WindowFocusEvent event;
						data.Self->Emit(event);
					}
					else
					{
						// Keys released while the window is in the background are never reported.
						Input::Reset();
						WindowLostFocusEvent event;
						data.Self->Emit(event);
					}
				});

				glfwSetKeyCallback(m_Window, [](GLFWwindow* window, int key, int scancode, int action, int mods)
				{
					(void)scancode;
					(void)mods;
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					if (key < 0 || key > Key::Last)
						return;
					KeyCode code = static_cast<KeyCode>(key);
					switch (action)
					{
						case GLFW_PRESS:
						{
							Input::SetKeyState(code, true);
							KeyPressedEvent event(code, false);
							data.Self->Emit(event);
							break;
						}
						case GLFW_RELEASE:
						{
							Input::SetKeyState(code, false);
							KeyReleasedEvent event(code);
							data.Self->Emit(event);
							break;
						}
						case GLFW_REPEAT:
						{
							KeyPressedEvent event(code, true);
							data.Self->Emit(event);
							break;
						}
					}
				});

				glfwSetCharCallback(m_Window, [](GLFWwindow* window, unsigned int codepoint)
				{
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					KeyTypedEvent event(codepoint);
					data.Self->Emit(event);
				});

				glfwSetMouseButtonCallback(m_Window, [](GLFWwindow* window, int button, int action, int mods)
				{
					(void)mods;
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					if (button < 0 || button > Mouse::Last)
						return;
					MouseCode code = static_cast<MouseCode>(button);
					Input::SetMouseButtonState(code, action == GLFW_PRESS);
					if (action == GLFW_PRESS)
					{
						MouseButtonPressedEvent event(code);
						data.Self->Emit(event);
					}
					else
					{
						MouseButtonReleasedEvent event(code);
						data.Self->Emit(event);
					}
				});

				glfwSetScrollCallback(m_Window, [](GLFWwindow* window, double xOffset, double yOffset)
				{
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					MouseScrolledEvent event(static_cast<float>(xOffset), static_cast<float>(yOffset));
					data.Self->Emit(event);
				});

				glfwSetCursorPosCallback(m_Window, [](GLFWwindow* window, double x, double y)
				{
					WindowData& data = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
					Input::SetMousePosition({ static_cast<float>(x), static_cast<float>(y) });
					MouseMovedEvent event(static_cast<float>(x), static_cast<float>(y));
					data.Self->Emit(event);
				});
			}

			// GLFW maps controllers through SDL's controller database (Xbox, PlayStation, Switch
			// Pro and 8BitDo pads included), so every pad reports the standard layout.
			void PollGamepads()
			{
				for (uint32_t index = 0; index < Gamepad::MaxGamepads; index++)
				{
					int joystick = GLFW_JOYSTICK_1 + static_cast<int>(index);
					GLFWgamepadstate state;
					bool connected = glfwJoystickIsGamepad(joystick) && glfwGetGamepadState(joystick, &state);
					if (connected != m_GamepadConnected[index])
					{
						m_GamepadConnected[index] = connected;
						Input::SetGamepadConnected(index, connected);
						if (connected)
						{
							GamepadConnectedEvent event(index);
							Emit(event);
						}
						else
						{
							GamepadDisconnectedEvent event(index);
							Emit(event);
						}
					}
					if (!connected)
						continue;

					// GLFW's button order matches Slapshot's Gamepad enumeration.
					for (int button = 0; button <= Gamepad::Last; button++)
						Input::SetGamepadButtonState(index, static_cast<GamepadCode>(button), state.buttons[button] == GLFW_PRESS);
					for (int axis = 0; axis <= Gamepad::AxisLast; axis++)
						Input::SetGamepadAxis(index, static_cast<Gamepad::Axis>(axis), state.axes[axis]);
				}
			}
		private:
			GLFWwindow* m_Window = nullptr;
			WindowData m_Data;
			Scope<MetalContext> m_MetalContext;
			Scope<SoftwareContext> m_SoftwareContext;
			Scope<MetalContext> m_Presenter;
			std::array<bool, Gamepad::MaxGamepads> m_GamepadConnected{};
		};

	}

	Scope<Window> CreateMacWindow(const WindowProps& props)
	{
		return CreateScope<MacWindow>(props);
	}

}
