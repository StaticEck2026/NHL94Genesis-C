#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/MegaDrive/Console.h"
#include "Slapshot/MegaDrive/ControllerPorts.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Slapshot::MegaDrive {

	enum class ModuleType : uint8_t
	{
		// A ready-made cartridge image (.bin, .md, .gen) supplied by the user.
		Rom = 0,
		// 68000 assembly (asm68k / vasm syntax) assembled by Slapshot's own assembler, optionally
		// with Z80 assembly for a sound driver.
		Assembly,
		// C compiled for the 68000 with an m68k GCC toolchain and Slapshot's C runtime.
		C,
		// A C program compiled into Slapshot that drives the emulated hardware (HostedProgram.h).
		Hosted
	};

	enum class SharedValueType : uint8_t
	{
		U8, S8, U16, S16, U32, S32
	};

	// A named value in the program's work RAM that scripts may read and write.
	struct SharedValue
	{
		std::string Name;
		uint32_t Address = 0;
		SharedValueType Type = SharedValueType::U16;
	};

	struct ModuleSymbol
	{
		std::string Name;
		uint32_t Address = 0;
	};

	// A Mega Drive module definition: a `.ssmd` JSON file, or a bare ROM / source file treated
	// as a module with default settings.
	//
	//   {
	//     "Module": "Title",
	//     "Type": "Assembly",                     // Rom | Assembly | C | Hosted
	//     "Sources": ["main.asm"],                // Assembly: the 68000 file to assemble; C: .c/.s files
	//     "Z80Sources": ["sound.z80"],            // Assembly: built first to <name>.bin, includable with incbin
	//     "IncludeDirectories": ["include"],
	//     "Defines": { "DEBUG": 1 },
	//     "Rom": { "Path": "game.bin", "Environment": "MY_ROM" },   // Rom, Hosted: the user's image
	//     "Program": "nhl94",                     // Hosted
	//     "Region": "NTSC",                       // NTSC | PAL
	//     "Controllers": ["SixButton", "ThreeButton"],   // or ["EA4WayPlay"]
	//     "SaveRam": "saves/title.srm",           // kept in the user data directory
	//     "LinkLibgcc": false,                    // C: link the toolchain's libgcc (only for 68000 multilibs)
	//     "Shared": { "score": { "Address": "0xFF0010", "Type": "U16" }, "lives": "lives_symbol" }
	//   }
	//
	// Paths are relative to the module file. ROM paths may instead come from an environment
	// variable, so retail images never need to live in the project.
	struct ModuleDefinition
	{
		std::string Name;
		ModuleType Type = ModuleType::Rom;
		std::filesystem::path BaseDirectory;
		std::vector<std::filesystem::path> Sources;
		std::vector<std::filesystem::path> Z80Sources;
		std::vector<std::filesystem::path> IncludeDirectories;
		std::vector<std::pair<std::string, int64_t>> Defines;
		std::filesystem::path RomPath;
		std::string RomEnvironment;
		std::string Program;
		VideoStandard Standard = VideoStandard::NTSC;
		std::vector<PortDevice> Controllers = { PortDevice::ThreeButton, PortDevice::ThreeButton };
		std::filesystem::path SaveRamPath;
		// Rom modules: a JSON object of symbol name -> address, written by the exporter for
		// modules it prebuilt.
		std::filesystem::path SymbolsPath;
		bool LinkLibgcc = false;
		// Shared values given by address; those given by symbol name are resolved after the build.
		std::vector<SharedValue> Shared;
		std::vector<std::pair<std::string, std::string>> SharedSymbols;
		std::vector<SharedValueType> SharedSymbolTypes;

		// Reads a .ssmd file, or makes a definition for a ROM (.bin/.md/.gen/.smd), assembly
		// (.asm/.s68/.68k/.s with Motorola syntax) or C (.c) file. When `<path>.prebuilt.ssmd`
		// exists (an exported game), that prebuilt definition is used instead. Returns nullopt
		// with `error` set.
		static std::optional<ModuleDefinition> Load(const std::filesystem::path& path, std::string& error);

		// Where an exported game keeps the prebuilt version of the module at `path`.
		static std::filesystem::path GetPrebuiltPath(const std::filesystem::path& path);
		// Writes `rom` and the symbols beside the module and a prebuilt definition that loads
		// them with this module's other settings. Used by the exporter.
		[[nodiscard]] bool WritePrebuilt(const std::filesystem::path& modulePath, const std::vector<uint8_t>& rom,
			const std::vector<ModuleSymbol>& symbols, std::string& error) const;
		static std::optional<ModuleDefinition> Parse(const std::string& json, const std::filesystem::path& baseDirectory, std::string& error);

		// Where the ROM image is, after the environment variable (if any) is consulted.
		std::optional<std::filesystem::path> ResolveRomPath() const;
	};

	struct ModuleBuildResult
	{
		bool Success = false;
		std::vector<uint8_t> Rom;
		std::vector<ModuleSymbol> Symbols;
		std::vector<SharedValue> Shared;
		// Diagnostics and tool output, one message per line, for the editor's console.
		std::vector<std::string> Messages;
		// Errors only: file:line: message.
		std::vector<std::string> Errors;
	};

	// An m68k GCC toolchain for C modules.
	struct Toolchain
	{
		std::filesystem::path Compiler;
		std::filesystem::path ObjectCopy;
		std::filesystem::path SymbolDump;

		// Looks, in order, at $SLAPSHOT_M68K_PREFIX (e.g. "/opt/m68k/bin/m68k-elf-"), then for
		// m68k-elf-gcc and m68k-linux-gnu-gcc on PATH and in Homebrew's directories.
		static std::optional<Toolchain> Find();
	};

	class ModuleBuilder
	{
	public:
		// Builds the module's ROM image. Intermediate files go to `buildDirectory`.
		static ModuleBuildResult Build(const ModuleDefinition& definition, const std::filesystem::path& buildDirectory);

		// Builds when needed and starts a console running the module. Returns nullptr with
		// `error` set when the build or the start fails; the build messages are in `build`.
		static Ref<Console> CreateConsole(const ModuleDefinition& definition, const std::filesystem::path& buildDirectory,
			ModuleBuildResult& build, std::string& error);
	};

	const char* ToString(ModuleType type);
	const char* ToString(SharedValueType type);
	uint32_t GetSize(SharedValueType type);

}
