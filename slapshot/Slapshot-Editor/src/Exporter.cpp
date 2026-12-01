#include "Exporter.h"

#include "Slapshot/Core/Base.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Paths.h"
#include "Slapshot/Core/Process.h"
#include "Slapshot/MegaDrive/Module.h"
#include "Slapshot/Project/Project.h"

#include <nlohmann/json.hpp>

#include <set>

namespace Slapshot {

	namespace {

		std::string EscapeXml(const std::string& text)
		{
			std::string escaped;
			for (char c : text)
			{
				switch (c)
				{
					case '&':  escaped += "&amp;"; break;
					case '<':  escaped += "&lt;"; break;
					case '>':  escaped += "&gt;"; break;
					case '"':  escaped += "&quot;"; break;
					case '\'': escaped += "&apos;"; break;
					default:   escaped += c; break;
				}
			}
			return escaped;
		}

		std::string SanitizeIdentifier(const std::string& name)
		{
			std::string identifier;
			for (char c : name)
			{
				if (std::isalnum(static_cast<unsigned char>(c)))
					identifier += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				else if (c == '-' || c == '.')
					identifier += c;
			}
			return identifier.empty() ? std::string("game") : identifier;
		}

		// Every ModulePath used by a MegaDrive component in the scenes and prefabs under `assets`.
		std::set<std::string> FindModulePaths(const std::filesystem::path& assets)
		{
			std::set<std::string> modules;
			std::error_code error;
			for (auto it = std::filesystem::recursive_directory_iterator(assets, error); !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
			{
				std::string extension = it->path().extension().string();
				if (!it->is_regular_file(error) || (extension != ".sscene" && extension != ".ssprefab"))
					continue;

				auto text = FileSystem::ReadText(it->path());
				nlohmann::json json = text ? nlohmann::json::parse(*text, nullptr, false) : nlohmann::json();
				if (json.is_discarded() || !json.is_object())
					continue;

				std::vector<const nlohmann::json*> entities;
				if (json.contains("Entities") && json["Entities"].is_array())
					for (const auto& entity : json["Entities"])
						entities.push_back(&entity);
				if (json.contains("Prefab"))
					entities.push_back(&json["Prefab"]);

				for (const nlohmann::json* entity : entities)
				{
					if (!entity->is_object() || !entity->contains("Components") || !(*entity)["Components"].is_object())
						continue;
					const nlohmann::json& components = (*entity)["Components"];
					if (components.contains("MegaDrive") && components["MegaDrive"].is_object() && components["MegaDrive"].contains("ModulePath")
						&& components["MegaDrive"]["ModulePath"].is_string() && !components["MegaDrive"]["ModulePath"].get<std::string>().empty())
						modules.insert(components["MegaDrive"]["ModulePath"].get<std::string>());
				}
			}
			return modules;
		}

		std::string MakeInfoPlist(const std::string& name, const std::string& executable, const std::string& identifier, const std::string& version)
		{
			return std::format(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key>
	<string>en</string>
	<key>CFBundleDisplayName</key>
	<string>{0}</string>
	<key>CFBundleExecutable</key>
	<string>{1}</string>
	<key>CFBundleIdentifier</key>
	<string>{2}</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>CFBundleName</key>
	<string>{0}</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>{3}</string>
	<key>CFBundleVersion</key>
	<string>{3}</string>
	<key>LSMinimumSystemVersion</key>
	<string>13.3</string>
	<key>LSApplicationCategoryType</key>
	<string>public.app-category.games</string>
	<key>NSHighResolutionCapable</key>
	<true/>
	<key>NSSupportsAutomaticGraphicsSwitching</key>
	<true/>
</dict>
</plist>
)", EscapeXml(name), EscapeXml(executable), EscapeXml(identifier), EscapeXml(version));
		}

	}

	std::filesystem::path Exporter::FindRuntimeExecutable()
	{
		std::filesystem::path directory = Process::GetExecutablePath().parent_path();
		for (const char* name : { "Slapshot-Runtime", "slapshot-runtime" })
		{
			if (FileSystem::Exists(directory / name))
				return directory / name;
		}
#ifdef SS_RUNTIME_EXECUTABLE
		if (FileSystem::Exists(SS_RUNTIME_EXECUTABLE))
			return SS_RUNTIME_EXECUTABLE;
#endif
		return {};
	}

	ExportResult Exporter::ExportApp(const ExportOptions& options)
	{
		ExportResult result;
		auto fail = [&](std::string message)
		{
			result.Error = std::move(message);
			result.Messages.push_back("error: " + result.Error);
			return result;
		};

		Ref<Project> project = Project::GetActive();
		if (!project)
			return fail("no project is open");

		std::string name = options.AppName.empty() ? project->GetConfig().Name : options.AppName;
		if (name.empty() || name.find_first_of("/\\:") != std::string::npos)
			return fail("the application name must be non-empty and contain no path separators");
		std::filesystem::path runtime = options.RuntimeExecutable.empty() ? FindRuntimeExecutable() : options.RuntimeExecutable;
		if (runtime.empty() || !FileSystem::Exists(runtime))
			return fail("the Slapshot runtime executable was not found (build the Slapshot-Runtime target)");

		std::filesystem::path app = options.OutputDirectory / (name + ".app");
		std::filesystem::path contents = app / "Contents";
		std::filesystem::path resources = contents / "Resources";
		std::filesystem::path projectOut = resources / "Project";

		if (FileSystem::Exists(app) && !FileSystem::Remove(app))
			return fail(std::format("could not replace '{}'", app.string()));
		if (!FileSystem::CreateDirectories(contents / "MacOS") || !FileSystem::CreateDirectories(projectOut))
			return fail(std::format("could not create '{}'", app.string()));

		// The runtime, renamed to the game.
		std::error_code error;
		std::filesystem::copy_file(runtime, contents / "MacOS" / name, std::filesystem::copy_options::overwrite_existing, error);
		if (error)
			return fail(std::format("could not copy the runtime: {}", error.message()));
		std::filesystem::permissions(contents / "MacOS" / name, std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec
			| std::filesystem::perms::others_read | std::filesystem::perms::others_exec, error);
		result.Messages.push_back(std::format("runtime: {}", runtime.filename().string()));

		// Engine resources.
		if (auto engineResources = Paths::GetResourceDirectory())
		{
			for (const auto& entry : std::filesystem::directory_iterator(*engineResources, error))
			{
				if (!FileSystem::Copy(entry.path(), resources / entry.path().filename()))
					return fail(std::format("could not copy the engine resource '{}'", entry.path().filename().string()));
			}
		}

		// The project file and its assets (without build caches).
		std::filesystem::path assetsIn = Project::GetAssetDirectory();
		std::filesystem::path assetsRelative = project->GetConfig().AssetDirectory;
		std::filesystem::path assetsOut = projectOut / assetsRelative;
		if (!FileSystem::CreateDirectories(assetsOut))
			return fail("could not create the asset directory in the bundle");
		for (auto it = std::filesystem::recursive_directory_iterator(assetsIn, error); !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
		{
			const std::filesystem::path& path = it->path();
			if (path.filename() == ".slapshot")
			{
				it.disable_recursion_pending();
				continue;
			}
			std::filesystem::path relative = std::filesystem::relative(path, assetsIn, error);
			if (it->is_directory(error))
			{
				(void)FileSystem::CreateDirectories(assetsOut / relative);
			}
			else if (it->is_regular_file(error) && path.extension() != ".srm")
			{
				std::filesystem::copy_file(path, assetsOut / relative, std::filesystem::copy_options::overwrite_existing, error);
				if (error)
					return fail(std::format("could not copy '{}': {}", relative.string(), error.message()));
			}
		}
		std::filesystem::path projectFile = projectOut / project->GetFilePath().filename();
		std::filesystem::copy_file(project->GetFilePath(), projectFile, std::filesystem::copy_options::overwrite_existing, error);
		if (error)
			return fail("could not copy the project file (save the project first)");

		// Mega Drive modules: assembly and C are shipped prebuilt.
		std::filesystem::path buildDirectory = Project::GetProjectDirectory() / ".slapshot" / "export-build";
		for (const std::string& modulePath : FindModulePaths(assetsOut))
		{
			std::filesystem::path source = assetsIn / modulePath;
			if (!FileSystem::IsInside(source, assetsIn))
				return fail(std::format("the module path '{}' leaves the asset directory", modulePath));

			std::string loadError;
			auto definition = MegaDrive::ModuleDefinition::Load(source, loadError);
			if (!definition)
				return fail(std::format("module '{}': {}", modulePath, loadError));

			if (definition->Type == MegaDrive::ModuleType::Assembly || definition->Type == MegaDrive::ModuleType::C)
			{
				MegaDrive::ModuleBuildResult build = MegaDrive::ModuleBuilder::Build(*definition, buildDirectory / modulePath);
				if (!build.Success)
					return fail(std::format("module '{}' failed to build: {}", modulePath, build.Errors.empty() ? std::string("unknown error") : build.Errors.front()));
				std::string writeError;
				if (!definition->WritePrebuilt(assetsOut / modulePath, build.Rom, build.Symbols, writeError))
					return fail(writeError);
				result.Messages.push_back(std::format("module {}: prebuilt ({} bytes)", modulePath, build.Rom.size()));
			}
			else
			{
				std::string where = definition->RomEnvironment.empty() ? definition->RomPath.string() : std::format("${} or {}", definition->RomEnvironment, definition->RomPath.string());
				result.Messages.push_back(std::format("module {}: needs the player's own ROM image at run time ({})", modulePath, where));
			}
		}

		if (!FileSystem::WriteText(contents / "Info.plist", MakeInfoPlist(name, name, options.BundleIdentifier.empty() ? "com.slapshot." + SanitizeIdentifier(name) : options.BundleIdentifier, options.Version)))
			return fail("could not write Info.plist");
		(void)FileSystem::WriteText(contents / "PkgInfo", "APPL????");

#ifdef SS_PLATFORM_MACOS
		if (options.Sign)
		{
			ProcessResult sign = Process::Run("/usr/bin/codesign", { "--force", "--deep", "--sign", "-", app.string() });
			if (!sign.Succeeded())
				return fail(std::format("codesign failed: {}", sign.Output));
			result.Messages.push_back("signed (ad hoc)");
		}
#endif

		result.Success = true;
		result.AppPath = app;
		return result;
	}

}
