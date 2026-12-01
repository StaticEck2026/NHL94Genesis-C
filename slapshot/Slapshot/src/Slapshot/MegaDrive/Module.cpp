#include "Slapshot/Core/JsonUtils.h"
#include "Slapshot/MegaDrive/Module.h"

#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Paths.h"
#include "Slapshot/Core/Process.h"
#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"
#include "Slapshot/MegaDrive/Assembler/Z80Assembler.h"
#include "Slapshot/MegaDrive/EmulatedConsole.h"
#include "Slapshot/MegaDrive/HostedConsole.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <sstream>

namespace Slapshot::MegaDrive {

	namespace {

		using Json = nlohmann::json;

		std::string Lower(std::string text)
		{
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		std::optional<SharedValueType> ParseSharedType(const std::string& text)
		{
			static const std::pair<const char*, SharedValueType> types[] = {
				{ "U8", SharedValueType::U8 }, { "S8", SharedValueType::S8 }, { "U16", SharedValueType::U16 },
				{ "S16", SharedValueType::S16 }, { "U32", SharedValueType::U32 }, { "S32", SharedValueType::S32 }
			};
			for (const auto& [name, type] : types)
			{
				if (text == name)
					return type;
			}
			return std::nullopt;
		}

		std::optional<uint32_t> ParseAddress(const Json& node)
		{
			if (auto value = GetNonNegativeInteger(node))
				return static_cast<uint32_t>(*value & 0xFFFFFF);
			if (!node.is_string())
				return std::nullopt;
			std::string text = node.get<std::string>();
			int base = 10;
			size_t start = 0;
			if (text.starts_with("0x") || text.starts_with("0X"))
			{
				base = 16;
				start = 2;
			}
			else if (text.starts_with("$"))
			{
				base = 16;
				start = 1;
			}
			uint32_t value = 0;
			auto [end, error] = std::from_chars(text.data() + start, text.data() + text.size(), value, base);
			if (error != std::errc() || end != text.data() + text.size() || start == text.size())
				return std::nullopt;
			return value & 0xFFFFFF;
		}

		bool ReadPathList(const Json& json, const char* key, std::vector<std::filesystem::path>& out, std::string& error)
		{
			if (!json.contains(key))
				return true;
			const Json& node = json[key];
			if (node.is_string())
			{
				out.emplace_back(node.get<std::string>());
				return true;
			}
			if (!node.is_array())
			{
				error = std::format("\"{}\" must be a string or an array of strings", key);
				return false;
			}
			for (const Json& item : node)
			{
				if (!item.is_string())
				{
					error = std::format("\"{}\" must contain only strings", key);
					return false;
				}
				out.emplace_back(item.get<std::string>());
			}
			return true;
		}

		void AddMessages(ModuleBuildResult& result, const std::string& text)
		{
			std::istringstream stream(text);
			std::string line;
			while (std::getline(stream, line))
			{
				if (!line.empty())
					result.Messages.push_back(line);
			}
		}

		void AddDiagnostics(ModuleBuildResult& result, const AssemblyResult& assembly)
		{
			for (const AssemblerDiagnostic& diagnostic : assembly.Diagnostics)
			{
				const char* severity = diagnostic.Severity == DiagnosticSeverity::Error ? "error" : (diagnostic.Severity == DiagnosticSeverity::Warning ? "warning" : "note");
				std::string message = std::format("{}:{}: {}: {}", diagnostic.File, diagnostic.Line, severity, diagnostic.Message);
				result.Messages.push_back(message);
				if (diagnostic.Severity == DiagnosticSeverity::Error)
					result.Errors.push_back(message);
			}
		}

		// Shared values named by symbol get their addresses from the build's symbol table.
		bool ResolveShared(const ModuleDefinition& definition, ModuleBuildResult& result)
		{
			result.Shared = definition.Shared;
			for (size_t i = 0; i < definition.SharedSymbols.size(); i++)
			{
				const auto& [name, symbol] = definition.SharedSymbols[i];
				auto it = std::find_if(result.Symbols.begin(), result.Symbols.end(), [&](const ModuleSymbol& entry) { return entry.Name == symbol; });
				if (it == result.Symbols.end())
				{
					result.Errors.push_back(std::format("shared value '{}': the program has no symbol '{}'", name, symbol));
					result.Messages.push_back(result.Errors.back());
					return false;
				}
				result.Shared.push_back({ name, it->Address, definition.SharedSymbolTypes[i] });
			}
			return true;
		}

		ModuleBuildResult BuildRom(const ModuleDefinition& definition)
		{
			ModuleBuildResult result;
			auto path = definition.ResolveRomPath();
			if (!path)
			{
				std::string where = definition.RomEnvironment.empty() ? std::string("a \"Rom\" path") : std::format("the {} environment variable", definition.RomEnvironment);
				result.Errors.push_back(std::format("module '{}' needs a ROM image: set {}", definition.Name, where));
				result.Messages.push_back(result.Errors.back());
				return result;
			}
			auto data = FileSystem::ReadBinary(*path);
			if (!data)
			{
				result.Errors.push_back(std::format("could not read the ROM image '{}'", path->string()));
				result.Messages.push_back(result.Errors.back());
				return result;
			}
			result.Rom = std::move(*data);

			if (!definition.SymbolsPath.empty())
			{
				auto text = FileSystem::ReadText(definition.BaseDirectory / definition.SymbolsPath);
				Json symbols = text ? Json::parse(*text, nullptr, false) : Json();
				if (!symbols.is_object())
				{
					result.Errors.push_back(std::format("the symbol file '{}' is missing or not a JSON object", definition.SymbolsPath.string()));
					result.Messages.push_back(result.Errors.back());
					return result;
				}
				for (auto it = symbols.begin(); it != symbols.end(); ++it)
				{
					if (auto address = GetNonNegativeInteger(it.value()))
						result.Symbols.push_back({ it.key(), static_cast<uint32_t>(*address) & 0xFFFFFF });
				}
			}
			result.Success = true;
			return result;
		}

		ModuleBuildResult BuildAssembly(const ModuleDefinition& definition, const std::filesystem::path& buildDirectory)
		{
			ModuleBuildResult result;
			if (definition.Sources.size() != 1)
			{
				result.Errors.push_back("an assembly module has exactly one 68000 source (the file that includes the others)");
				result.Messages.push_back(result.Errors.back());
				return result;
			}

			AssemblerOptions options;
			options.Defines = definition.Defines;
			options.IncludeDirectories.push_back(definition.BaseDirectory);
			for (const auto& directory : definition.IncludeDirectories)
				options.IncludeDirectories.push_back(definition.BaseDirectory / directory);
			options.IncludeDirectories.push_back(buildDirectory);

			// Z80 drivers first, so the 68000 source can incbin them.
			Z80Assembler z80Assembler;
			for (const auto& source : definition.Z80Sources)
			{
				AssemblyResult z80 = z80Assembler.AssembleFile(definition.BaseDirectory / source, options);
				AddDiagnostics(result, z80);
				if (!z80.Success)
					return result;
				std::filesystem::path output = buildDirectory / (source.stem().string() + ".bin");
				if (!FileSystem::WriteBinary(output, z80.Binary))
				{
					result.Errors.push_back(std::format("could not write '{}'", output.string()));
					return result;
				}
				result.Messages.push_back(std::format("{}: {} bytes of Z80 code -> {}", source.string(), z80.Binary.size(), output.filename().string()));
			}

			M68000Assembler assembler;
			AssemblyResult assembly = assembler.AssembleFile(definition.BaseDirectory / definition.Sources[0], options);
			AddDiagnostics(result, assembly);
			if (!assembly.Success)
				return result;
			if (assembly.Origin != 0)
			{
				result.Errors.push_back(std::format("the program starts at ${:06X}; a cartridge image must start at $000000 (the vector table)", assembly.Origin));
				result.Messages.push_back(result.Errors.back());
				return result;
			}

			result.Rom = std::move(assembly.Binary);
			for (const AssemblerSymbol& symbol : assembly.Symbols)
				result.Symbols.push_back({ symbol.Name, static_cast<uint32_t>(symbol.Value) & 0xFFFFFF });
			result.Messages.push_back(std::format("{}: {} bytes, {} symbols", definition.Sources[0].string(), result.Rom.size(), result.Symbols.size()));
			result.Success = ResolveShared(definition, result);
			return result;
		}

		ModuleBuildResult BuildC(const ModuleDefinition& definition, const std::filesystem::path& buildDirectory)
		{
			ModuleBuildResult result;
			auto fail = [&](const std::string& message)
			{
				result.Errors.push_back(message);
				result.Messages.push_back(message);
				return result;
			};

			std::optional<Toolchain> toolchain = Toolchain::Find();
			if (!toolchain)
				return fail("C modules need an m68k GCC toolchain (m68k-elf-gcc): install one, or set SLAPSHOT_M68K_PREFIX to its prefix");
			auto resources = Paths::GetResourceDirectory();
			if (!resources)
				return fail("the Slapshot resources (the Mega Drive C runtime) were not found; set SLAPSHOT_RESOURCES");
			std::filesystem::path runtime = *resources / "MegaDrive" / "C";
			if (definition.Sources.empty())
				return fail("a C module needs at least one source file");

			std::vector<std::string> flags = {
				"-m68000", "-O2", "-ffreestanding", "-fno-builtin", "-fno-pic", "-fno-asynchronous-unwind-tables",
				"-fno-exceptions", "-Wall", "-I" + runtime.string(), "-I" + definition.BaseDirectory.string()
			};
			for (const auto& directory : definition.IncludeDirectories)
				flags.push_back("-I" + (definition.BaseDirectory / directory).string());
			for (const auto& [name, value] : definition.Defines)
				flags.push_back(std::format("-D{}={}", name, value));

			std::vector<std::filesystem::path> sources = { runtime / "crt0.s", runtime / "slapshot_md.c" };
			for (const auto& source : definition.Sources)
				sources.push_back(definition.BaseDirectory / source);

			if (!FileSystem::CreateDirectories(buildDirectory))
				return fail(std::format("could not create the build directory '{}'", buildDirectory.string()));

			std::vector<std::string> objects;
			for (size_t i = 0; i < sources.size(); i++)
			{
				std::filesystem::path object = buildDirectory / std::format("{:02}_{}.o", i, sources[i].stem().string());
				std::vector<std::string> arguments = flags;
				arguments.insert(arguments.end(), { "-c", sources[i].string(), "-o", object.string() });
				ProcessResult compile = Process::Run(toolchain->Compiler, arguments, buildDirectory);
				AddMessages(result, compile.Output);
				if (!compile.Succeeded())
					return fail(std::format("compiling {} failed{}", sources[i].filename().string(), compile.TimedOut ? " (timed out)" : ""));
				objects.push_back(object.string());
			}

			std::filesystem::path elf = buildDirectory / "module.elf";
			std::vector<std::string> linkArguments = { "-m68000", "-nostdlib", "-Wl,--build-id=none", "-T", (runtime / "md.ld").string() };
			linkArguments.insert(linkArguments.end(), objects.begin(), objects.end());
			if (definition.LinkLibgcc)
				linkArguments.push_back("-lgcc");
			linkArguments.insert(linkArguments.end(), { "-o", elf.string() });
			ProcessResult link = Process::Run(toolchain->Compiler, linkArguments, buildDirectory);
			AddMessages(result, link.Output);
			if (!link.Succeeded())
				return fail("linking failed");

			std::filesystem::path binary = buildDirectory / "module.bin";
			ProcessResult copy = Process::Run(toolchain->ObjectCopy, { "-O", "binary", elf.string(), binary.string() }, buildDirectory);
			AddMessages(result, copy.Output);
			if (!copy.Succeeded())
				return fail("objcopy failed");

			auto rom = FileSystem::ReadBinary(binary);
			if (!rom)
				return fail("could not read the linked ROM image");
			result.Rom = std::move(*rom);

			ProcessResult symbols = Process::Run(toolchain->SymbolDump, { elf.string() }, buildDirectory);
			if (symbols.Succeeded())
			{
				std::istringstream stream(symbols.Output);
				std::string address, kind, name;
				while (stream >> address)
				{
					if (!(stream >> kind >> name))
						break;
					uint32_t value = 0;
					if (std::from_chars(address.data(), address.data() + address.size(), value, 16).ec == std::errc())
						result.Symbols.push_back({ name, value & 0xFFFFFF });
				}
			}
			result.Messages.push_back(std::format("{} bytes, {} symbols", result.Rom.size(), result.Symbols.size()));
			result.Success = ResolveShared(definition, result);
			return result;
		}

	}

	const char* ToString(ModuleType type)
	{
		switch (type)
		{
			case ModuleType::Rom:      return "Rom";
			case ModuleType::Assembly: return "Assembly";
			case ModuleType::C:        return "C";
			case ModuleType::Hosted:   return "Hosted";
		}
		return "Rom";
	}

	const char* ToString(SharedValueType type)
	{
		switch (type)
		{
			case SharedValueType::U8:  return "U8";
			case SharedValueType::S8:  return "S8";
			case SharedValueType::U16: return "U16";
			case SharedValueType::S16: return "S16";
			case SharedValueType::U32: return "U32";
			case SharedValueType::S32: return "S32";
		}
		return "U8";
	}

	uint32_t GetSize(SharedValueType type)
	{
		switch (type)
		{
			case SharedValueType::U8: case SharedValueType::S8:   return 1;
			case SharedValueType::U16: case SharedValueType::S16: return 2;
			case SharedValueType::U32: case SharedValueType::S32: return 4;
		}
		return 1;
	}

	std::filesystem::path ModuleDefinition::GetPrebuiltPath(const std::filesystem::path& path)
	{
		std::filesystem::path prebuilt = path;
		prebuilt += ".prebuilt.ssmd";
		return prebuilt;
	}

	bool ModuleDefinition::WritePrebuilt(const std::filesystem::path& modulePath, const std::vector<uint8_t>& rom,
		const std::vector<ModuleSymbol>& symbols, std::string& error) const
	{
		std::filesystem::path base = modulePath.parent_path();
		std::string stem = modulePath.filename().string();
		std::filesystem::path romFile = base / (stem + ".rom");
		std::filesystem::path symbolsFile = base / (stem + ".symbols.json");

		Json symbolTable = Json::object();
		for (const ModuleSymbol& symbol : symbols)
			symbolTable[symbol.Name] = symbol.Address;

		Json controllers = Json::array();
		for (PortDevice device : Controllers)
		{
			switch (device)
			{
				case PortDevice::None:        controllers.push_back("None"); break;
				case PortDevice::ThreeButton: controllers.push_back("ThreeButton"); break;
				case PortDevice::SixButton:   controllers.push_back("SixButton"); break;
				case PortDevice::EA4WayPlay:  controllers.push_back("EA4WayPlay"); break;
			}
		}

		// Shared values by address: the symbols they named are resolved now.
		Json shared = Json::object();
		for (const SharedValue& value : Shared)
			shared[value.Name] = { { "Address", value.Address }, { "Type", ToString(value.Type) } };
		for (size_t i = 0; i < SharedSymbols.size(); i++)
		{
			auto it = std::find_if(symbols.begin(), symbols.end(), [&](const ModuleSymbol& symbol) { return symbol.Name == SharedSymbols[i].second; });
			if (it == symbols.end())
			{
				error = std::format("shared value '{}': no symbol '{}'", SharedSymbols[i].first, SharedSymbols[i].second);
				return false;
			}
			shared[SharedSymbols[i].first] = { { "Address", it->Address }, { "Type", ToString(SharedSymbolTypes[i]) } };
		}

		Json definition = {
			{ "Module", Name }, { "Type", "Rom" }, { "Rom", romFile.filename().string() }, { "Symbols", symbolsFile.filename().string() },
			{ "Region", Standard == VideoStandard::PAL ? "PAL" : "NTSC" }, { "Controllers", std::move(controllers) }, { "Shared", std::move(shared) }
		};
		if (!SaveRamPath.empty())
			definition["SaveRam"] = SaveRamPath.generic_string();

		if (!FileSystem::WriteBinary(romFile, rom) || !FileSystem::WriteText(symbolsFile, symbolTable.dump(1, '\t'))
			|| !FileSystem::WriteText(GetPrebuiltPath(modulePath), definition.dump(1, '\t')))
		{
			error = std::format("could not write the prebuilt module beside '{}'", modulePath.string());
			return false;
		}
		return true;
	}

	std::optional<ModuleDefinition> ModuleDefinition::Load(const std::filesystem::path& path, std::string& error)
	{
		if (std::filesystem::path prebuilt = GetPrebuiltPath(path); FileSystem::Exists(prebuilt))
		{
			auto text = FileSystem::ReadText(prebuilt);
			if (!text)
			{
				error = std::format("could not read '{}'", prebuilt.string());
				return std::nullopt;
			}
			return Parse(*text, path.parent_path(), error);
		}

		std::string extension = Lower(path.extension().string());
		std::filesystem::path base = path.parent_path();

		if (extension == ".ssmd")
		{
			auto text = FileSystem::ReadText(path);
			if (!text)
			{
				error = std::format("could not read '{}'", path.string());
				return std::nullopt;
			}
			auto definition = Parse(*text, base, error);
			if (definition && definition->Name.empty())
				definition->Name = path.stem().string();
			return definition;
		}

		ModuleDefinition definition;
		definition.Name = path.stem().string();
		definition.BaseDirectory = base;
		if (extension == ".bin" || extension == ".md" || extension == ".gen" || extension == ".smd")
		{
			definition.Type = ModuleType::Rom;
			definition.RomPath = path.filename();
		}
		else if (extension == ".asm" || extension == ".s68" || extension == ".68k" || extension == ".s")
		{
			definition.Type = ModuleType::Assembly;
			definition.Sources.push_back(path.filename());
		}
		else if (extension == ".c")
		{
			definition.Type = ModuleType::C;
			definition.Sources.push_back(path.filename());
		}
		else
		{
			error = std::format("'{}' is not a Mega Drive module (.ssmd), ROM (.bin, .md, .gen), assembly (.asm, .s) or C (.c) file", path.filename().string());
			return std::nullopt;
		}
		return definition;
	}

	std::optional<ModuleDefinition> ModuleDefinition::Parse(const std::string& text, const std::filesystem::path& baseDirectory, std::string& error)
	{
		Json json = Json::parse(text, nullptr, false);
		if (json.is_discarded() || !json.is_object())
		{
			error = "a module file must be a JSON object";
			return std::nullopt;
		}

		ModuleDefinition definition;
		definition.BaseDirectory = baseDirectory;

		auto readString = [&](const char* key, std::string& value)
		{
			if (!json.contains(key))
				return true;
			if (!json[key].is_string())
			{
				error = std::format("\"{}\" must be a string", key);
				return false;
			}
			value = json[key].get<std::string>();
			return true;
		};

		std::string type = "Rom", region = "NTSC", saveRam, symbols;
		if (!readString("Module", definition.Name) || !readString("Type", type) || !readString("Program", definition.Program)
			|| !readString("Region", region) || !readString("SaveRam", saveRam) || !readString("Symbols", symbols))
			return std::nullopt;
		definition.SymbolsPath = symbols;

		if (type == "Rom")
			definition.Type = ModuleType::Rom;
		else if (type == "Assembly")
			definition.Type = ModuleType::Assembly;
		else if (type == "C")
			definition.Type = ModuleType::C;
		else if (type == "Hosted")
			definition.Type = ModuleType::Hosted;
		else
		{
			error = std::format("unknown module type \"{}\" (expected Rom, Assembly, C or Hosted)", type);
			return std::nullopt;
		}

		if (region == "NTSC")
			definition.Standard = VideoStandard::NTSC;
		else if (region == "PAL")
			definition.Standard = VideoStandard::PAL;
		else
		{
			error = "\"Region\" must be \"NTSC\" or \"PAL\"";
			return std::nullopt;
		}
		definition.SaveRamPath = saveRam;

		if (!ReadPathList(json, "Sources", definition.Sources, error) || !ReadPathList(json, "Z80Sources", definition.Z80Sources, error)
			|| !ReadPathList(json, "IncludeDirectories", definition.IncludeDirectories, error))
			return std::nullopt;

		if (json.contains("LinkLibgcc"))
		{
			if (!json["LinkLibgcc"].is_boolean())
			{
				error = "\"LinkLibgcc\" must be true or false";
				return std::nullopt;
			}
			definition.LinkLibgcc = json["LinkLibgcc"].get<bool>();
		}

		if (json.contains("Defines"))
		{
			if (!json["Defines"].is_object())
			{
				error = "\"Defines\" must be an object of integers";
				return std::nullopt;
			}
			for (auto it = json["Defines"].begin(); it != json["Defines"].end(); ++it)
			{
				if (!it.value().is_number_integer())
				{
					error = std::format("define \"{}\" must be an integer", it.key());
					return std::nullopt;
				}
				definition.Defines.emplace_back(it.key(), it.value().get<int64_t>());
			}
		}

		if (json.contains("Rom"))
		{
			const Json& rom = json["Rom"];
			if (rom.is_string())
			{
				definition.RomPath = rom.get<std::string>();
			}
			else if (rom.is_object())
			{
				if ((rom.contains("Path") && !rom["Path"].is_string()) || (rom.contains("Environment") && !rom["Environment"].is_string()))
				{
					error = "\"Rom\" needs string \"Path\" and/or \"Environment\" fields";
					return std::nullopt;
				}
				if (rom.contains("Path"))
					definition.RomPath = rom["Path"].get<std::string>();
				if (rom.contains("Environment"))
					definition.RomEnvironment = rom["Environment"].get<std::string>();
			}
			else
			{
				error = "\"Rom\" must be a path or an object";
				return std::nullopt;
			}
		}

		if (json.contains("Controllers"))
		{
			const Json& controllers = json["Controllers"];
			if (!controllers.is_array() || controllers.size() > 2)
			{
				error = "\"Controllers\" must be an array of at most two devices";
				return std::nullopt;
			}
			definition.Controllers.clear();
			for (const Json& controller : controllers)
			{
				std::string name = controller.is_string() ? controller.get<std::string>() : std::string();
				if (name == "None")
					definition.Controllers.push_back(PortDevice::None);
				else if (name == "ThreeButton")
					definition.Controllers.push_back(PortDevice::ThreeButton);
				else if (name == "SixButton")
					definition.Controllers.push_back(PortDevice::SixButton);
				else if (name == "EA4WayPlay" && definition.Controllers.empty())
					definition.Controllers.push_back(PortDevice::EA4WayPlay);
				else
				{
					error = "controllers are \"None\", \"ThreeButton\", \"SixButton\" or (first, alone) \"EA4WayPlay\"";
					return std::nullopt;
				}
			}
		}

		if (json.contains("Shared"))
		{
			const Json& shared = json["Shared"];
			if (!shared.is_object())
			{
				error = "\"Shared\" must be an object";
				return std::nullopt;
			}
			for (auto it = shared.begin(); it != shared.end(); ++it)
			{
				const Json& value = it.value();
				SharedValueType valueType = SharedValueType::U16;
				if (value.is_object() && value.contains("Type"))
				{
					auto parsed = value["Type"].is_string() ? ParseSharedType(value["Type"].get<std::string>()) : std::nullopt;
					if (!parsed)
					{
						error = std::format("shared value \"{}\": Type must be U8, S8, U16, S16, U32 or S32", it.key());
						return std::nullopt;
					}
					valueType = *parsed;
				}

				if (value.is_string() || (value.is_object() && value.contains("Symbol")))
				{
					const Json& symbol = value.is_string() ? value : value["Symbol"];
					if (!symbol.is_string())
					{
						error = std::format("shared value \"{}\": Symbol must be a string", it.key());
						return std::nullopt;
					}
					definition.SharedSymbols.emplace_back(it.key(), symbol.get<std::string>());
					definition.SharedSymbolTypes.push_back(valueType);
					continue;
				}

				auto address = value.is_object() && value.contains("Address") ? ParseAddress(value["Address"]) : std::nullopt;
				if (!address)
				{
					error = std::format("shared value \"{}\": give an \"Address\" (\"0xFF0010\", \"$FF0010\" or a number) or a \"Symbol\"", it.key());
					return std::nullopt;
				}
				definition.Shared.push_back({ it.key(), *address, valueType });
			}
		}

		switch (definition.Type)
		{
			case ModuleType::Rom:
				if (definition.RomPath.empty() && definition.RomEnvironment.empty())
				{
					error = "a Rom module needs \"Rom\"";
					return std::nullopt;
				}
				break;
			case ModuleType::Assembly:
			case ModuleType::C:
				if (definition.Sources.empty())
				{
					error = "the module needs \"Sources\"";
					return std::nullopt;
				}
				break;
			case ModuleType::Hosted:
				if (definition.Program.empty())
				{
					error = "a Hosted module needs \"Program\"";
					return std::nullopt;
				}
				break;
		}
		return definition;
	}

	std::optional<std::filesystem::path> ModuleDefinition::ResolveRomPath() const
	{
		if (!RomEnvironment.empty())
		{
			if (const char* value = std::getenv(RomEnvironment.c_str()); value && *value)
				return std::filesystem::path(value);
		}
		if (RomPath.empty())
			return std::nullopt;
		return RomPath.is_absolute() ? RomPath : BaseDirectory / RomPath;
	}

	std::optional<Toolchain> Toolchain::Find()
	{
		auto fromPrefix = [](const std::string& prefix) -> std::optional<Toolchain>
		{
			auto compiler = Process::FindExecutable(prefix + "gcc", { "/opt/homebrew/bin", "/usr/local/bin" });
			auto objcopy = Process::FindExecutable(prefix + "objcopy", { "/opt/homebrew/bin", "/usr/local/bin" });
			auto nm = Process::FindExecutable(prefix + "nm", { "/opt/homebrew/bin", "/usr/local/bin" });
			if (!compiler || !objcopy || !nm)
				return std::nullopt;
			return Toolchain{ *compiler, *objcopy, *nm };
		};

		if (const char* prefix = std::getenv("SLAPSHOT_M68K_PREFIX"); prefix && *prefix)
			return fromPrefix(prefix);
		for (const char* prefix : { "m68k-elf-", "m68k-linux-gnu-" })
		{
			if (auto toolchain = fromPrefix(prefix))
				return toolchain;
		}
		return std::nullopt;
	}

	ModuleBuildResult ModuleBuilder::Build(const ModuleDefinition& definition, const std::filesystem::path& buildDirectory)
	{
		switch (definition.Type)
		{
			case ModuleType::Rom:
			{
				ModuleBuildResult result = BuildRom(definition);
				if (result.Success)
					result.Success = ResolveShared(definition, result);
				return result;
			}
			case ModuleType::Assembly: return BuildAssembly(definition, buildDirectory);
			case ModuleType::C:        return BuildC(definition, buildDirectory);
			case ModuleType::Hosted:
			{
				ModuleBuildResult result;
				// A hosted program is already compiled in; only its ROM (if any) is needed.
				const SlapshotHostedProgram* program = HostedProgramRegistry::Find(definition.Program);
				if (!program)
				{
					result.Errors.push_back(std::format("this build of Slapshot has no hosted program \"{}\"", definition.Program));
					result.Messages.push_back(result.Errors.back());
					return result;
				}
				if (program->RomSize != 0)
					result = BuildRom(definition);
				else
					result.Success = true;
				if (result.Success)
					result.Success = ResolveShared(definition, result);
				return result;
			}
		}
		return {};
	}

	Ref<Console> ModuleBuilder::CreateConsole(const ModuleDefinition& definition, const std::filesystem::path& buildDirectory,
		ModuleBuildResult& build, std::string& error)
	{
		build = Build(definition, buildDirectory);
		if (!build.Success)
		{
			error = build.Errors.empty() ? std::string("the module failed to build") : build.Errors.front();
			return nullptr;
		}

		Ref<Console> console;
		if (definition.Type == ModuleType::Hosted)
		{
			const SlapshotHostedProgram* program = HostedProgramRegistry::Find(definition.Program);
			console = CreateRef<HostedConsole>(*program, std::move(build.Rom), definition.Standard);
		}
		else
		{
			console = CreateRef<EmulatedConsole>(std::move(build.Rom), definition.Standard);
		}

		if (console->HasFailed())
		{
			error = console->GetError();
			return nullptr;
		}

		ControllerPorts& controllers = console->GetControllers();
		for (uint32_t port = 0; port < definition.Controllers.size(); port++)
			controllers.SetDevice(port, definition.Controllers[port]);
		return console;
	}

}
