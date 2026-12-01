#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"
#include "Slapshot/MegaDrive/Assembler/Z80Assembler.h"

#include <fstream>
#include <string>
#include <vector>

using namespace Slapshot::MegaDrive;

// Replays the encodings frozen by tools/AssemblerDifferential.py. Every record is an instruction that
// Slapshot's assembler and an independent assembler (GNU as for the 68000, z80asm for the Z80) assembled
// to the same bytes, or that both rejected. The oracles are not needed to run the test.

namespace {

	struct VectorCounts
	{
		uint32_t Encodings = 0;
		uint32_t Rejections = 0;
		uint32_t Failures = 0;
	};

	std::string Hex(const std::vector<uint8_t>& bytes, size_t count)
	{
		static const char* c_Digits = "0123456789ABCDEF";
		std::string text;
		for (size_t index = 0; index < count; index++)
		{
			text.push_back(c_Digits[bytes[index] >> 4]);
			text.push_back(c_Digits[bytes[index] & 15]);
		}
		return text;
	}

	VectorCounts ReplayVectors(const char* fileName, bool z80)
	{
		VectorCounts counts;
		std::ifstream stream(std::string(SS_TEST_DATA_DIR) + "/Assembler/" + fileName);
		REQUIRE_MESSAGE(stream.good(), "missing test data file " << fileName);

		std::string line;
		while (std::getline(stream, line))
		{
			if (line.empty() || line[0] == '#')
				continue;
			size_t firstTab = line.find('\t');
			size_t secondTab = line.find('\t', firstTab + 1);
			REQUIRE(secondTab != std::string::npos);
			std::string flags = line.substr(0, firstTab);
			std::string expected = line.substr(firstTab + 1, secondTab - firstTab - 1);
			std::string instruction = line.substr(secondTab + 1);

			AssemblerOptions options;
			options.OptimizeAddQuick = options.OptimizeSubQuick = options.OptimizeMoveQuick = flags.find('Q') != std::string::npos;
			options.OptimizeZeroDisplacement = flags.find('Z') != std::string::npos;
			std::string unit = "BACK:\n\t" + instruction + "\n\tnop\nFWD:\n";
			AssemblyResult result = z80 ? Z80Assembler().AssembleSource(unit, "unit", options) : M68000Assembler().AssembleSource(unit, "unit", options);

			size_t nopSize = z80 ? 1 : 2;
			bool passed = false;
			if (expected == "!")
			{
				counts.Rejections++;
				passed = !result.Success;
			}
			else
			{
				counts.Encodings++;
				passed = result.Success && result.Binary.size() >= nopSize && Hex(result.Binary, result.Binary.size() - nopSize) == expected;
			}
			if (!passed)
			{
				counts.Failures++;
				// Report the first few in full; a systematic break would otherwise print thousands of lines.
				if (counts.Failures <= 10)
					FAIL_CHECK("vector failed: '" << instruction << "' options " << flags << " expected " << expected << " got "
						<< (result.Success ? Hex(result.Binary, result.Binary.size()) : std::string("an error")));
			}
		}
		return counts;
	}

}

TEST_CASE("68000 encodings match the vectors verified against GNU as")
{
	VectorCounts counts = ReplayVectors("M68000Encodings.txt", false);
	CHECK(counts.Failures == 0);
	// Guards against a truncated or empty data file passing silently.
	CHECK(counts.Encodings > 5000);
	CHECK(counts.Rejections > 2000);
}

TEST_CASE("Z80 encodings match the vectors verified against z80asm")
{
	VectorCounts counts = ReplayVectors("Z80Encodings.txt", true);
	CHECK(counts.Failures == 0);
	CHECK(counts.Encodings > 800);
	CHECK(counts.Rejections > 1000);
}
