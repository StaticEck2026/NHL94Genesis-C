// The Scene's handling of MegaDriveComponent: starting modules, running them in step with the
// game, mapping input and showing their picture.
#include "Slapshot/Scene/Scene.h"

#include "Slapshot/MegaDrive/ModuleInstance.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Scene/Entity.h"

#include <filesystem>

namespace Slapshot {

	namespace {

		std::filesystem::path GetBuildDirectory(const std::string& modulePath)
		{
			std::filesystem::path base = Project::GetActive()
				? Project::GetProjectDirectory() / ".slapshot" / "build"
				: std::filesystem::temp_directory_path() / "slapshot-build";
			// One directory per module path, so two modules never share intermediate files.
			std::string name = modulePath;
			for (char& c : name)
			{
				if (c == '/' || c == '\\' || c == ':' || c == '.')
					c = '_';
			}
			return base / name;
		}

		void UpdateDisplay(MegaDriveComponent& component)
		{
			std::vector<uint8_t> pixels;
			uint32_t width = 0, height = 0;
			component.Runtime->GetConsole().CopyFramebuffer(pixels, width, height);
			if (width == 0 || height == 0)
				return;

			if (!component.Display || component.Display->GetWidth() != width || component.Display->GetHeight() != height)
			{
				TextureSpecification specification;
				specification.Width = width;
				specification.Height = height;
				specification.Format = ImageFormat::RGBA8;
				specification.Filter = TextureFilter::Nearest;
				component.Display = Texture2D::Create(specification);
			}
			if (component.Display)
				component.Display->SetData(pixels);
		}

	}

	bool Scene::StartMegaDrive(Entity entity)
	{
		auto& component = entity.GetComponent<MegaDriveComponent>();
		if (component.Runtime)
			return true;
		if (component.ModulePath.empty())
			return false;

		auto path = AssetManager::ResolvePath(component.ModulePath);
		if (!path)
		{
			component.Error = std::format("the module path '{}' is outside the project", component.ModulePath);
			return false;
		}

		std::string error;
		Ref<MegaDrive::ModuleInstance> instance = MegaDrive::ModuleInstance::Create(*path, GetBuildDirectory(component.ModulePath), error);
		if (!instance)
		{
			component.Error = error;
			SS_CORE_ERROR("Mega Drive module '{}' did not start: {}", component.ModulePath, error);
			return false;
		}

		instance->SetVolume(component.Volume);
		component.Runtime = instance;
		component.Error.clear();
		UpdateDisplay(component);
		return true;
	}

	void Scene::UpdateMegaDrives(Timestep ts)
	{
		bool inputClaimed = false;
		for (EntityHandle handle : m_Registry.View<MegaDriveComponent>())
		{
			Entity entity = { handle, this };
			auto& component = entity.GetComponent<MegaDriveComponent>();
			if (!component.Running)
				continue;
			if (!component.Runtime && component.Error.empty() && !StartMegaDrive(entity))
				continue;
			if (!component.Runtime)
				continue;

			MegaDrive::Console& console = component.Runtime->GetConsole();
			// Only the first module that accepts input gets the keyboard and gamepads.
			if (component.AcceptInput && !inputClaimed)
			{
				for (uint32_t player = 0; player < MegaDrive::ControllerPorts::MaxPlayers; player++)
					console.GetControllers().SetButtons(player, MegaDrive::ReadMappedPad(player));
				inputClaimed = true;
			}

			component.Runtime->SetVolume(component.Volume);
			if (component.Runtime->Update(ts.GetSeconds()) > 0)
			{
				UpdateDisplay(component);

				if (!component.MirrorPalettePath.empty())
				{
					if (!component.MirrorPalette)
						component.MirrorPalette = AssetManager::GetPalette(component.MirrorPalettePath);
					if (component.MirrorPalette)
						component.MirrorPalette->SetFromCRAM(console.GetVdp().GetCRAM());
				}
			}

			if (console.HasFailed() && component.Error.empty())
				component.Error = console.GetError();
		}
	}

	void Scene::StopMegaDrives()
	{
		for (EntityHandle handle : m_Registry.View<MegaDriveComponent>())
		{
			auto& component = m_Registry.Get<MegaDriveComponent>(handle);
			component.Runtime.reset();
			component.Display.reset();
			component.MirrorPalette.reset();
			component.Error.clear();
		}
	}

	void Scene::OnMegaDriveRemoved(EntityHandle entity)
	{
		auto& component = m_Registry.Get<MegaDriveComponent>(entity);
		component.Runtime.reset();
		component.Display.reset();
	}

}
