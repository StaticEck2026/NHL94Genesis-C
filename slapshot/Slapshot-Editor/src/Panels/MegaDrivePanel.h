#pragma once

#include "EditorContext.h"
#include "ImGui/ImGuiLayer.h"

#include <string>

namespace Slapshot {

	namespace MegaDrive {
		class ModuleInstance;
	}

	// The Mega Drive debugger for the selected (or first) running module: run control, CPU
	// registers, disassembly with breakpoints, memory, VDP state and the shared values.
	class MegaDrivePanel
	{
	public:
		MegaDrivePanel(EditorContext& context, ImGuiLayer& imgui)
			: m_Context(context), m_ImGui(imgui)
		{
		}

		void OnImGuiRender();
	private:
		Entity FindTarget();
		void DrawControls(MegaDrive::ModuleInstance& instance);
		void DrawCpu(MegaDrive::ModuleInstance& instance);
		void DrawDisassembly(MegaDrive::ModuleInstance& instance);
		void DrawMemory(MegaDrive::ModuleInstance& instance);
		void DrawVdp(MegaDrive::ModuleInstance& instance);
		void DrawShared(MegaDrive::ModuleInstance& instance);
		Ref<Texture2D> UploadImage(Ref<Texture2D>& cache, const std::vector<uint32_t>& pixels, uint32_t width, uint32_t height);
	private:
		EditorContext& m_Context;
		ImGuiLayer& m_ImGui;
		uint32_t m_MemoryAddress = 0xFF0000;
		int m_TilePalette = 0;
		int m_Plane = 0;
		Ref<Texture2D> m_TilesTexture;
		Ref<Texture2D> m_PlaneTexture;
	};

}
