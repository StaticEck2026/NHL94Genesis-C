#include <doctest/doctest.h>

#include "TestUtils.h"

#include "Slapshot/MegaDrive/EmulatedConsole.h"
#include "Slapshot/MegaDrive/HostedConsole.h"
#include "Slapshot/MegaDrive/Module.h"

using namespace Slapshot;
using namespace Slapshot::MegaDrive;

namespace {

	const std::filesystem::path c_DataDirectory = std::filesystem::path(SS_TEST_DATA_DIR) / "MegaDrive";

	std::optional<ModuleDefinition> Parse(const std::string& json, std::string& error)
	{
		return ModuleDefinition::Parse(json, "/project", error);
	}

	const SharedValue* FindShared(const ModuleBuildResult& build, const std::string& name)
	{
		for (const SharedValue& value : build.Shared)
		{
			if (value.Name == name)
				return &value;
		}
		return nullptr;
	}

}

TEST_CASE("Module definitions parse every field")
{
	std::string error;
	auto definition = Parse(R"({
		"Module": "Game", "Type": "Assembly", "Sources": "main.asm", "Z80Sources": ["a.z80", "b.z80"],
		"IncludeDirectories": ["inc"], "Defines": { "DEBUG": 1, "LEVEL": -3 }, "Region": "PAL",
		"Controllers": ["SixButton", "None"], "SaveRam": "game.srm", "LinkLibgcc": true,
		"Shared": { "score": { "Address": "0xFF0010", "Type": "U32" }, "hp": { "Address": "$FF0020", "Type": "S8" },
		            "x": { "Address": 16711728 }, "lives": "Lives", "y": { "Symbol": "PlayerY", "Type": "S16" } }
	})", error);
	REQUIRE_MESSAGE(definition, error);
	CHECK(definition->Name == "Game");
	CHECK(definition->Type == ModuleType::Assembly);
	CHECK(definition->Sources == std::vector<std::filesystem::path>{ "main.asm" });
	CHECK(definition->Z80Sources.size() == 2);
	CHECK(definition->Defines == std::vector<std::pair<std::string, int64_t>>{ { "DEBUG", 1 }, { "LEVEL", -3 } });
	CHECK(definition->Standard == VideoStandard::PAL);
	CHECK(definition->Controllers == std::vector<PortDevice>{ PortDevice::SixButton, PortDevice::None });
	CHECK(definition->SaveRamPath == "game.srm");
	CHECK(definition->LinkLibgcc);
	REQUIRE(definition->Shared.size() == 3);
	CHECK(definition->Shared[0].Address == 0xFF0020);
	CHECK(definition->Shared[0].Type == SharedValueType::S8);
	CHECK(definition->Shared[1].Address == 0xFF0010);
	CHECK(definition->Shared[2].Address == 0xFF0030);
	CHECK(definition->SharedSymbols.size() == 2);

	auto hosted = Parse(R"({ "Type": "Hosted", "Program": "nhl94", "Rom": { "Environment": "SLAPSHOT_TEST_NO_SUCH_VARIABLE", "Path": "/roms/nhl94.bin" }, "Controllers": ["EA4WayPlay"] })", error);
	REQUIRE_MESSAGE(hosted, error);
	CHECK(hosted->ResolveRomPath() == std::filesystem::path("/roms/nhl94.bin"));
	CHECK(hosted->Controllers == std::vector<PortDevice>{ PortDevice::EA4WayPlay });

	auto relative = Parse(R"({ "Type": "Rom", "Rom": "game.bin" })", error);
	REQUIRE(relative);
	CHECK(relative->ResolveRomPath() == std::filesystem::path("/project/game.bin"));
}

TEST_CASE("Malformed module definitions are rejected with a reason")
{
	std::string error;
	const char* bad[] = {
		"not json", "[1]", R"({ "Type": "Floppy" })", R"({ "Type": "Rom" })", R"({ "Type": "C" })",
		R"({ "Type": "Hosted" })", R"({ "Type": "Rom", "Rom": 5 })", R"({ "Type": "Rom", "Rom": "a", "Region": "SECAM" })",
		R"({ "Type": "C", "Sources": [1] })", R"({ "Type": "C", "Sources": ["a.c"], "Defines": { "X": "y" } })",
		R"({ "Type": "C", "Sources": ["a.c"], "Controllers": ["Lightgun"] })",
		R"({ "Type": "C", "Sources": ["a.c"], "Controllers": ["ThreeButton", "EA4WayPlay"] })",
		R"({ "Type": "C", "Sources": ["a.c"], "Controllers": ["ThreeButton", "ThreeButton", "ThreeButton"] })",
		R"({ "Type": "C", "Sources": ["a.c"], "Shared": { "x": { "Address": "0xZZ" } } })",
		R"({ "Type": "C", "Sources": ["a.c"], "Shared": { "x": { "Address": 1, "Type": "F32" } } })",
		R"({ "Type": "C", "Sources": ["a.c"], "Shared": { "x": 7 } })",
		R"({ "Type": "C", "Sources": ["a.c"], "LinkLibgcc": "yes" })",
	};
	for (const char* json : bad)
	{
		error.clear();
		CHECK_MESSAGE(!Parse(json, error), json);
		CHECK_MESSAGE(!error.empty(), json);
	}
}

TEST_CASE("Bare files load as modules by their extension")
{
	std::string error;
	CHECK(ModuleDefinition::Load("/a/game.bin", error)->Type == ModuleType::Rom);
	CHECK(ModuleDefinition::Load("/a/game.GEN", error)->Type == ModuleType::Rom);
	CHECK(ModuleDefinition::Load("/a/main.asm", error)->Type == ModuleType::Assembly);
	CHECK(ModuleDefinition::Load("/a/main.c", error)->Type == ModuleType::C);
	auto bare = ModuleDefinition::Load("/a/main.asm", error);
	CHECK(bare->Name == "main");
	CHECK(bare->BaseDirectory == "/a");
	CHECK_FALSE(ModuleDefinition::Load("/a/readme.txt", error));
	CHECK_FALSE(ModuleDefinition::Load("/a/missing.ssmd", error));
}

TEST_CASE("Build errors are reported with file and line, and no console is made")
{
	Tests::QuietLog quiet;
	Tests::TempDirectory directory;
	directory.Write("bad.asm", "\torg 0\n\tdc.l 0,Start\nStart:\n\tmove.w d0,(a8)\n");
	std::string error;
	auto definition = ModuleDefinition::Load(directory / "bad.asm", error);
	REQUIRE(definition);
	ModuleBuildResult build;
	CHECK(ModuleBuilder::CreateConsole(*definition, directory / "build", build, error) == nullptr);
	REQUIRE_FALSE(build.Errors.empty());
	CHECK(build.Errors[0].find("bad.asm:4:") != std::string::npos);
	CHECK(error == build.Errors[0]);

	directory.Write("origin.asm", "\torg $1000\n\tnop\n");
	definition = ModuleDefinition::Load(directory / "origin.asm", error);
	CHECK(ModuleBuilder::CreateConsole(*definition, directory / "build", build, error) == nullptr);
	CHECK(error.find("must start at $000000") != std::string::npos);

	directory.Write("symbol.ssmd", R"({ "Type": "Assembly", "Sources": ["ok.asm"], "Shared": { "x": "Nowhere" } })");
	directory.Write("ok.asm", "\torg 0\n\tdc.l $FFFE00,Start\n\tdcb.b $200-*,0\nStart:\n\tbra.s Start\n");
	definition = ModuleDefinition::Load(directory / "symbol.ssmd", error);
	REQUIRE(definition);
	CHECK(ModuleBuilder::CreateConsole(*definition, directory / "build", build, error) == nullptr);
	CHECK(error.find("no symbol 'Nowhere'") != std::string::npos);

	auto missingRom = ModuleDefinition::Parse(R"({ "Type": "Rom", "Rom": { "Environment": "SLAPSHOT_TEST_NO_SUCH_VARIABLE" } })", directory.GetPath(), error);
	REQUIRE(missingRom);
	CHECK(ModuleBuilder::CreateConsole(*missingRom, directory / "build", build, error) == nullptr);
	CHECK(error.find("SLAPSHOT_TEST_NO_SUCH_VARIABLE") != std::string::npos);

	auto unknownProgram = ModuleDefinition::Parse(R"({ "Type": "Hosted", "Program": "nope" })", directory.GetPath(), error);
	CHECK(ModuleBuilder::CreateConsole(*unknownProgram, directory / "build", build, error) == nullptr);
	CHECK(error.find("no hosted program \"nope\"") != std::string::npos);
}

TEST_CASE("A ROM module loads the user's image from a path or the environment")
{
	Tests::TempDirectory directory;
	// Build a cartridge with the assembler, then load it as a plain ROM image.
	std::string error;
	auto source = ModuleDefinition::Load(c_DataDirectory / "TestRom.ssmd", error);
	REQUIRE(source);
	ModuleBuildResult built = ModuleBuilder::Build(*source, directory / "build");
	REQUIRE(built.Success);
	REQUIRE(FileSystem::WriteBinary(directory / "cart.bin", built.Rom));

	auto definition = ModuleDefinition::Load(directory / "cart.bin", error);
	REQUIRE(definition);
	ModuleBuildResult build;
	Ref<Console> console = ModuleBuilder::CreateConsole(*definition, directory / "build", build, error);
	REQUIRE_MESSAGE(console, error);
	for (int frame = 0; frame < 5; frame++)
		console->RunFrame();
	CHECK(console->ReadWorkRam32(0x0008) > 0);

	setenv("SLAPSHOT_TEST_ROM_PATH", (directory / "cart.bin").c_str(), 1);
	auto fromEnvironment = ModuleDefinition::Parse(R"({ "Type": "Rom", "Rom": { "Environment": "SLAPSHOT_TEST_ROM_PATH", "Path": "elsewhere.bin" } })", "/nowhere", error);
	REQUIRE(fromEnvironment);
	CHECK(ModuleBuilder::CreateConsole(*fromEnvironment, directory / "build", build, error) != nullptr);
	unsetenv("SLAPSHOT_TEST_ROM_PATH");
}

TEST_CASE("Controllers from the module are plugged in")
{
	Tests::TempDirectory directory;
	std::string error;
	auto definition = ModuleDefinition::Load(c_DataDirectory / "TestRom.ssmd", error);
	REQUIRE(definition);
	ModuleBuildResult build;
	Ref<Console> console = ModuleBuilder::CreateConsole(*definition, directory.GetPath(), build, error);
	REQUIRE(console);
	CHECK(console->GetControllers().GetDevice(0) == PortDevice::SixButton);
	CHECK(console->GetControllers().GetDevice(1) == PortDevice::ThreeButton);
	const SharedValue* pad = FindShared(build, "pad");
	REQUIRE(pad);
	CHECK(pad->Address == 0xFF0004);
	CHECK(pad->Type == SharedValueType::U16);
}

TEST_CASE("A C module compiles with the m68k toolchain and runs on the emulated 68000")
{
	if (!Toolchain::Find())
	{
		MESSAGE("no m68k GCC toolchain found (m68k-elf-gcc or m68k-linux-gnu-gcc): skipping the C module test");
		return;
	}

	Tests::TempDirectory directory;
	std::string error;
	auto definition = ModuleDefinition::Load(c_DataDirectory / "CModule" / "CModule.ssmd", error);
	REQUIRE_MESSAGE(definition, error);
	ModuleBuildResult build;
	Ref<Console> console = ModuleBuilder::CreateConsole(*definition, directory.GetPath(), build, error);
	for (const std::string& message : build.Messages)
		INFO(message);
	REQUIRE_MESSAGE(console, error);

	const SharedValue* score = FindShared(build, "score");
	const SharedValue* in = FindShared(build, "in");
	const SharedValue* out = FindShared(build, "out");
	REQUIRE(score);
	REQUIRE(in);
	REQUIRE(out);
	CHECK(score->Address >= 0xFF0000);

	console->GetControllers().SetButtons(0, PadButton::Start | PadButton::Left);
	// The start-up code clears uninitialised data, so shared values are written once it ran.
	for (int frame = 0; frame < 5; frame++)
		console->RunFrame();
	console->WriteWorkRam16(in->Address & 0xFFFF, 20);
	for (int frame = 0; frame < 5; frame++)
		console->RunFrame();
	REQUIRE_FALSE(console->HasFailed());

	uint16_t frames = console->ReadWorkRam16(score->Address & 0xFFFF);
	CHECK(frames >= 8);
	CHECK(console->ReadWorkRam16(out->Address & 0xFFFF) == 41);

	auto symbol = [&](const std::string& name)
	{
		for (const ModuleSymbol& entry : build.Symbols)
		{
			if (entry.Name == name)
				return entry.Address & 0xFFFF;
		}
		FAIL("missing symbol " << name);
		return 0u;
	};
	// 32-bit multiply and signed divide/modulo through the runtime's 68000 helpers.
	CHECK(console->ReadWorkRam32(symbol("product")) == static_cast<uint32_t>(frames * 100000));
	CHECK(static_cast<int32_t>(console->ReadWorkRam32(symbol("quotient"))) == -1234567 / (frames + 2));
	CHECK(static_cast<int32_t>(console->ReadWorkRam32(symbol("remainder_value"))) == 1234567 % (frames + 2));
	CHECK(console->ReadWorkRam16(symbol("buttons")) == (0x0080 | 0x0004));
	// The backdrop colour from the module's own header file.
	CHECK(console->GetVdp().GetFramebuffer()[100 * Vdp::MaxWidth + 100] == Vdp::ColorToRGBA(0x00E0));

	SUBCASE("compile errors come back with file and line")
	{
		Tests::QuietLog quiet;
		directory.Write("broken.c", "int main(void) { return undefined_name; }\n");
		auto broken = ModuleDefinition::Load(directory / "broken.c", error);
		REQUIRE(broken);
		ModuleBuildResult failed = ModuleBuilder::Build(*broken, directory / "broken");
		CHECK_FALSE(failed.Success);
		bool mentioned = false;
		for (const std::string& message : failed.Messages)
			mentioned |= message.find("broken.c:1") != std::string::npos;
		CHECK(mentioned);
	}
}
