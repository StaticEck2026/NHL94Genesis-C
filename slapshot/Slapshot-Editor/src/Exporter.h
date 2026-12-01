#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Slapshot {

	struct ExportOptions
	{
		// The .app bundle is created inside this directory.
		std::filesystem::path OutputDirectory;
		// Bundle name; defaults to the project's name.
		std::string AppName;
		// Defaults to "com.slapshot.<name>".
		std::string BundleIdentifier;
		std::string Version = "1.0";
		// The Slapshot runtime executable to ship (Slapshot-Runtime). Found automatically when empty.
		std::filesystem::path RuntimeExecutable;
		// Ad-hoc code signature (macOS; Apple Silicon requires one to launch).
		bool Sign = true;
	};

	struct ExportResult
	{
		bool Success = false;
		std::filesystem::path AppPath;
		std::vector<std::string> Messages;
		std::string Error;
	};

	// Packages the active project as a standalone macOS application:
	//
	//   <Name>.app/Contents/Info.plist
	//   <Name>.app/Contents/MacOS/<Name>             the Slapshot runtime
	//   <Name>.app/Contents/Resources/               engine resources
	//   <Name>.app/Contents/Resources/Project/       the project and its assets
	//
	// Assembly and C Mega Drive modules used by the project's scenes and prefabs are built and
	// shipped prebuilt, so players need no toolchain. ROM and hosted modules that need the user's
	// own cartridge image still look for it at run time (it is never packaged).
	class Exporter
	{
	public:
		static ExportResult ExportApp(const ExportOptions& options);

		// Where the runtime executable is expected: beside the running executable.
		static std::filesystem::path FindRuntimeExecutable();
	};

}
