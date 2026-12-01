#include "Panels/MegaDrivePanel.h"

#include "Panels/EditorUI.h"
#include "Slapshot/MegaDrive/EmulatedConsole.h"
#include "Slapshot/MegaDrive/M68000Disassembler.h"
#include "Slapshot/MegaDrive/ModuleInstance.h"

#include <imgui.h>

#include <map>

namespace Slapshot {

	Entity MegaDrivePanel::FindTarget()
	{
		Entity selected = m_Context.GetSelectedEntity();
		if (selected && selected.HasComponent<MegaDriveComponent>())
			return selected;
		Scene& scene = *m_Context.GetActiveScene();
		for (EntityHandle handle : scene.GetAllEntitiesWith<MegaDriveComponent>())
			return { handle, &scene };
		return {};
	}

	Ref<Texture2D> MegaDrivePanel::UploadImage(Ref<Texture2D>& cache, const std::vector<uint32_t>& pixels, uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			return nullptr;
		if (!cache || cache->GetWidth() != width || cache->GetHeight() != height)
		{
			TextureSpecification specification;
			specification.Width = width;
			specification.Height = height;
			specification.Format = ImageFormat::RGBA8;
			cache = Texture2D::Create(specification);
		}
		cache->SetData(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(pixels.data()), pixels.size() * 4));
		return cache;
	}

	void MegaDrivePanel::OnImGuiRender()
	{
		ImGui::Begin("Mega Drive");

		Entity entity = FindTarget();
		if (!entity)
		{
			UI::HelpText("Add a MegaDrive component to an entity and play the scene to debug its module here.");
			ImGui::End();
			return;
		}

		auto& component = entity.GetComponent<MegaDriveComponent>();
		ImGui::Text("%s  -  %s", entity.GetName().c_str(), component.ModulePath.c_str());
		if (!component.Error.empty())
			UI::ErrorText(component.Error);
		if (!component.Runtime)
		{
			UI::HelpText(m_Context.GetSceneState() == SceneState::Play ? "The module is not running." : "Play the scene to run the module.");
			ImGui::End();
			return;
		}

		MegaDrive::ModuleInstance& instance = *component.Runtime;
		DrawControls(instance);
		if (ImGui::BeginTabBar("MegaDriveTabs"))
		{
			if (ImGui::BeginTabItem("CPU"))
			{
				DrawCpu(instance);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Code"))
			{
				DrawDisassembly(instance);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Memory"))
			{
				DrawMemory(instance);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("VDP"))
			{
				DrawVdp(instance);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Shared"))
			{
				DrawShared(instance);
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
		ImGui::End();
	}

	void MegaDrivePanel::DrawControls(MegaDrive::ModuleInstance& instance)
	{
		MegaDrive::Console& console = instance.GetConsole();
		bool paused = instance.IsPaused();
		if (ImGui::Button(paused ? "Run" : "Pause"))
			instance.SetPaused(!paused);
		ImGui::SameLine();
		if (ImGui::Button("Frame"))
			instance.RunFrames(1);
		ImGui::SameLine();
		auto* machine = console.GetKind() == MegaDrive::ConsoleKind::Emulated ? static_cast<MegaDrive::EmulatedConsole*>(&console) : nullptr;
		ImGui::BeginDisabled(machine == nullptr);
		if (ImGui::Button("Instruction") && machine)
			machine->StepInstruction();
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Reset"))
			console.Reset();
		ImGui::SameLine();
		ImGui::Text("Frame %llu", static_cast<unsigned long long>(console.GetFrameCount()));
		if (machine && machine->GetLastStopReason() == MegaDrive::StopReason::Breakpoint)
		{
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.2f, 1.0f), "breakpoint");
		}
		if (console.HasFailed())
			UI::ErrorText(console.GetError());
	}

	void MegaDrivePanel::DrawCpu(MegaDrive::ModuleInstance& instance)
	{
		MegaDrive::Console& console = instance.GetConsole();
		if (console.GetKind() != MegaDrive::ConsoleKind::Emulated)
		{
			UI::HelpText("This is a hosted program: its code runs natively, so there are no 68000 registers. Work RAM, the VDP and shared values are available.");
			return;
		}

		auto& machine = static_cast<MegaDrive::EmulatedConsole&>(console);
		MegaDrive::M68000State cpu = machine.GetM68000State();
		ImGui::Text("PC %06X   SR %04X   %s", cpu.PC, cpu.SR, cpu.Stopped ? "(stopped)" : "");
		if (ImGui::BeginTable("Registers", 4, ImGuiTableFlags_SizingFixedFit))
		{
			for (int i = 0; i < 8; i++)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); ImGui::Text("D%d", i);
				ImGui::TableNextColumn(); ImGui::Text("%08X", cpu.D[i]);
				ImGui::TableNextColumn(); ImGui::Text("A%d", i);
				ImGui::TableNextColumn(); ImGui::Text("%08X", cpu.A[i]);
			}
			ImGui::EndTable();
		}
		ImGui::Text("Cycles %llu", static_cast<unsigned long long>(cpu.TotalCycles));

		const MegaDrive::Z80State& z80 = machine.GetZ80State();
		ImGui::Separator();
		ImGui::Text("Z80 %s   PC %04X  SP %04X", machine.IsZ80Running() ? "running" : "held", z80.PC, z80.SP);
		ImGui::Text("AF %04X  BC %04X  DE %04X  HL %04X  IX %04X  IY %04X", z80.AF, z80.BC, z80.DE, z80.HL, z80.IX, z80.IY);
	}

	void MegaDrivePanel::DrawDisassembly(MegaDrive::ModuleInstance& instance)
	{
		if (instance.GetConsole().GetKind() != MegaDrive::ConsoleKind::Emulated)
		{
			UI::HelpText("Hosted programs run native code.");
			return;
		}
		auto& machine = static_cast<MegaDrive::EmulatedConsole&>(instance.GetConsole());

		std::map<uint32_t, const std::string*> labels;
		for (const MegaDrive::ModuleSymbol& symbol : instance.GetSymbols())
			labels.emplace(symbol.Address, &symbol.Name);

		UI::HelpText("Click a line to toggle a breakpoint.");
		uint32_t pc = machine.GetM68000State().PC;
		uint32_t address = pc;
		ImGui::BeginChild("Disassembly");
		for (int line = 0; line < 48; line++)
		{
			MegaDrive::M68000Instruction instruction = MegaDrive::DisassembleM68000([&machine](uint32_t a) { return machine.Peek16(a); }, address);
			if (auto it = labels.find(address); it != labels.end())
				ImGui::TextColored(ImVec4(0.5f, 0.8f, 1.0f, 1.0f), "%s:", it->second->c_str());

			bool breakpoint = machine.GetBreakpoints().contains(address);
			std::string text = std::format("{} {:06X}  {}", breakpoint ? "*" : " ", address, instruction.Text);
			ImGui::PushID(static_cast<int>(address));
			if (ImGui::Selectable(text.c_str(), address == pc))
			{
				if (breakpoint)
					machine.RemoveBreakpoint(address);
				else
					machine.AddBreakpoint(address);
			}
			ImGui::PopID();
			address = (address + std::max<uint32_t>(instruction.Length, 2)) & 0xFFFFFF;
		}
		ImGui::EndChild();
	}

	void MegaDrivePanel::DrawMemory(MegaDrive::ModuleInstance& instance)
	{
		MegaDrive::Console& console = instance.GetConsole();
		auto* machine = console.GetKind() == MegaDrive::ConsoleKind::Emulated ? static_cast<MegaDrive::EmulatedConsole*>(&console) : nullptr;

		ImGui::InputScalar("Address", ImGuiDataType_U32, &m_MemoryAddress, nullptr, nullptr, "%06X", ImGuiInputTextFlags_CharsHexadecimal);
		m_MemoryAddress &= 0xFFFFF0;
		if (!machine && !MegaDrive::ModuleInstance::IsWorkRamAddress(m_MemoryAddress))
		{
			UI::HelpText("Hosted programs expose work RAM ($E00000-$FFFFFF).");
			return;
		}

		ImGui::BeginChild("Memory");
		for (uint32_t row = 0; row < 32; row++)
		{
			uint32_t address = (m_MemoryAddress + row * 16) & 0xFFFFFF;
			std::string text = std::format("{:06X} ", address);
			std::string ascii;
			for (uint32_t i = 0; i < 16; i++)
			{
				uint32_t at = (address + i) & 0xFFFFFF;
				uint8_t value = machine ? machine->Peek8(at) : console.ReadWorkRam(at & 0xFFFF);
				text += std::format(" {:02X}", value);
				ascii += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : '.';
			}
			ImGui::TextUnformatted((text + "  " + ascii).c_str());
		}
		ImGui::EndChild();
	}

	void MegaDrivePanel::DrawVdp(MegaDrive::ModuleInstance& instance)
	{
		const MegaDrive::Vdp& vdp = instance.GetConsole().GetVdp();

		// Palettes: 4 lines of 16 swatches.
		ImGui::Text("Colour RAM");
		std::span<const uint16_t> cram = vdp.GetCRAM();
		for (size_t i = 0; i < cram.size(); i++)
		{
			uint32_t rgba = MegaDrive::Vdp::ColorToRGBA(cram[i]);
			ImVec4 color(static_cast<float>(rgba & 0xFF) / 255.0f, static_cast<float>((rgba >> 8) & 0xFF) / 255.0f, static_cast<float>((rgba >> 16) & 0xFF) / 255.0f, 1.0f);
			if (i % 16 != 0)
				ImGui::SameLine(0.0f, 2.0f);
			ImGui::PushID(static_cast<int>(i));
			ImGui::ColorButton("##color", color, ImGuiColorEditFlags_NoTooltip, ImVec2(14.0f, 14.0f));
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%zu: $%03X", i, cram[i]);
			ImGui::PopID();
		}

		if (ImGui::CollapsingHeader("Registers"))
		{
			for (uint32_t i = 0; i < MegaDrive::Vdp::RegisterCount; i++)
			{
				if (i % 8 != 0)
					ImGui::SameLine();
				ImGui::Text("%02u:%02X", i, vdp.GetRegister(i));
			}
		}

		if (ImGui::CollapsingHeader("Tiles"))
		{
			ImGui::SliderInt("Palette line", &m_TilePalette, 0, 3);
			std::vector<uint32_t> pixels;
			uint32_t width = 0, height = 0;
			vdp.RenderTiles(static_cast<uint32_t>(m_TilePalette), 0, 2048, 32, pixels, width, height);
			if (Ref<Texture2D> texture = UploadImage(m_TilesTexture, pixels, width, height))
				ImGui::Image(m_ImGui.GetTextureID(texture), ImVec2(static_cast<float>(width), static_cast<float>(height)));
		}

		if (ImGui::CollapsingHeader("Planes"))
		{
			ImGui::RadioButton("A", &m_Plane, 0);
			ImGui::SameLine();
			ImGui::RadioButton("B", &m_Plane, 1);
			ImGui::SameLine();
			ImGui::RadioButton("Window", &m_Plane, 2);
			std::vector<uint32_t> pixels;
			uint32_t width = 0, height = 0;
			vdp.RenderPlane(m_Plane == 0 ? MegaDrive::Vdp::Plane::A : (m_Plane == 1 ? MegaDrive::Vdp::Plane::B : MegaDrive::Vdp::Plane::Window), pixels, width, height);
			if (Ref<Texture2D> texture = UploadImage(m_PlaneTexture, pixels, width, height))
				ImGui::Image(m_ImGui.GetTextureID(texture), ImVec2(static_cast<float>(width), static_cast<float>(height)));
		}

		if (ImGui::CollapsingHeader("Sprites"))
		{
			if (ImGui::BeginTable("Sprites", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
			{
				for (const char* header : { "#", "X", "Y", "Size", "Tile", "Pal", "Link" })
					ImGui::TableSetupColumn(header);
				ImGui::TableHeadersRow();
				for (const auto& sprite : vdp.GetSprites())
				{
					ImGui::TableNextRow();
					ImGui::TableNextColumn(); ImGui::Text("%u", sprite.Index);
					ImGui::TableNextColumn(); ImGui::Text("%d", sprite.X);
					ImGui::TableNextColumn(); ImGui::Text("%d", sprite.Y);
					ImGui::TableNextColumn(); ImGui::Text("%ux%u", sprite.Width, sprite.Height);
					ImGui::TableNextColumn(); ImGui::Text("%u", sprite.Tile);
					ImGui::TableNextColumn(); ImGui::Text("%u", sprite.Palette);
					ImGui::TableNextColumn(); ImGui::Text("%u", sprite.Link);
				}
				ImGui::EndTable();
			}
		}
	}

	void MegaDrivePanel::DrawShared(MegaDrive::ModuleInstance& instance)
	{
		if (instance.GetSharedValues().empty())
		{
			UI::HelpText("The module shares no values. Add a \"Shared\" section to its .ssmd file.");
			return;
		}
		for (const MegaDrive::SharedValue& value : instance.GetSharedValues())
		{
			int64_t data = instance.ReadShared(value);
			std::string label = std::format("{} (${:06X}, {})", value.Name, value.Address, MegaDrive::ToString(value.Type));
			if (ImGui::InputScalar(label.c_str(), ImGuiDataType_S64, &data, nullptr, nullptr, nullptr, ImGuiInputTextFlags_EnterReturnsTrue))
				instance.WriteShared(value, data);
		}
	}

}
