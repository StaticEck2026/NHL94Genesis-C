#include <doctest/doctest.h>

#include "Slapshot/MegaDrive/Z80.h"

#include <array>
#include <cstdint>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace Slapshot::MegaDrive;

namespace {
	constexpr uint8_t c_FlagC = 0x01;
	constexpr uint8_t c_FlagN = 0x02;
	constexpr uint8_t c_FlagPV = 0x04;
	constexpr uint8_t c_FlagX = 0x08;
	constexpr uint8_t c_FlagH = 0x10;
	constexpr uint8_t c_FlagY = 0x20;
	constexpr uint8_t c_FlagZ = 0x40;
	constexpr uint8_t c_FlagS = 0x80;

	// 64 KiB of RAM plus a log of every port access.
	class RamBus : public Z80Bus
	{
	public:
		struct PortAccess
		{
			bool IsWrite = false;
			uint16_t Port = 0;
			uint8_t Value = 0;

			bool operator==(const PortAccess&) const = default;
		};

		uint8_t Read(uint16_t address) override { return Memory[address]; }
		void Write(uint16_t address, uint8_t value) override { Memory[address] = value; }

		uint8_t ReadPort(uint16_t port) override
		{
			Ports.push_back({ false, port, PortInput });
			return PortInput;
		}

		void WritePort(uint16_t port, uint8_t value) override { Ports.push_back({ true, port, value }); }

		uint8_t AcknowledgeInterrupt() override
		{
			Acknowledges++;
			return InterruptData;
		}

		void Load(uint16_t address, std::initializer_list<uint8_t> bytes)
		{
			for (uint8_t byte : bytes)
				Memory[address++] = byte;
		}

		std::array<uint8_t, 0x10000> Memory{};
		std::vector<PortAccess> Ports;
		uint8_t PortInput = 0xFF;
		uint8_t InterruptData = 0xFF;
		uint32_t Acknowledges = 0;
	};

	// A CPU with its own RAM. Reset() leaves PC at 0, where Program() places code.
	struct Machine
	{
		RamBus Bus;
		Z80 Cpu{ Bus };

		Machine() = default;

		Machine(std::initializer_list<uint8_t> program)
		{
			Bus.Load(0x0000, program);
			// Deterministic, convenient register values; tests override what they care about.
			Z80State state;
			state.AF = 0x0000;
			state.BC = 0x0000;
			state.DE = 0x0000;
			state.HL = 0x0000;
			state.IX = 0x0000;
			state.IY = 0x0000;
			state.SP = 0xF000;
			Cpu.SetState(state);
		}

		const Z80State& State() const { return Cpu.GetState(); }

		// Returns a copy for a test to modify and hand back through Cpu.SetState.
		Z80State Edit() const { return Cpu.GetState(); }

		uint8_t A() const { return static_cast<uint8_t>(State().AF >> 8); }
		uint8_t F() const { return static_cast<uint8_t>(State().AF); }

		void SetAF(uint8_t a, uint8_t f)
		{
			Z80State state = Cpu.GetState();
			state.AF = static_cast<uint16_t>((a << 8) | f);
			state.Q = f;
			Cpu.SetState(state);
		}

		int32_t Steps(int32_t count)
		{
			int32_t cycles = 0;
			for (int32_t i = 0; i < count; i++)
				cycles += Cpu.Step();
			return cycles;
		}

		// Runs until the CPU halts; returns the T-states consumed, or -1 if it never did.
		int64_t RunUntilHalt(int32_t maxSteps = 100000)
		{
			int64_t cycles = 0;
			for (int32_t i = 0; i < maxSteps; i++)
			{
				cycles += Cpu.Step();
				if (State().Halted)
					return cycles;
			}
			return -1;
		}
	};

	// --- Differential vectors (see tools/GenerateZ80Vectors.py for the format) ----------------

	enum class VectorGroup : uint8_t
	{
		Base = 0, CB, ED, DD, FD, DDCB, FDCB, Interrupt
	};

	constexpr uint32_t Mix(uint32_t x)
	{
		x ^= x >> 16;
		x *= 0x7FEB352Du;
		x ^= x >> 15;
		x *= 0x846CA68Bu;
		x ^= x >> 16;
		return x;
	}

	constexpr uint32_t CaseSeed(uint8_t group, uint8_t opcode, uint32_t index)
	{
		const uint32_t seed = Mix(((static_cast<uint32_t>(group) << 8) | opcode) * 0x9E3779B1u + index);
		return seed != 0 ? seed : 1;
	}

	constexpr uint8_t MemoryByte(uint32_t memorySeed, uint16_t address)
	{
		return static_cast<uint8_t>(Mix(memorySeed ^ (address * 0x9E3779B1u)) >> 24);
	}

	constexpr uint8_t PortByte(uint32_t memorySeed, uint16_t port)
	{
		return static_cast<uint8_t>(Mix(memorySeed ^ 0x5F356495u ^ (port * 0x9E3779B1u)) >> 24);
	}

	struct BusEvent
	{
		uint8_t Kind = 0;	// 0 memory write, 1 port write, 2 port read
		uint16_t Address = 0;
		uint8_t Value = 0;

		bool operator==(const BusEvent&) const = default;
	};

	// Memory is a pure function of the case's seed, overlaid with the instruction under test
	// and with whatever the instruction itself has written.
	class VectorBus : public Z80Bus
	{
	public:
		static constexpr uint32_t c_MaxEvents = 16;

		uint8_t Read(uint16_t address) override
		{
			for (uint32_t i = EventCount; i-- > 0;)
			{
				if (Events[i].Kind == 0 && Events[i].Address == address)
					return Events[i].Value;
			}
			const uint16_t offset = static_cast<uint16_t>(address - CodeAddress);
			if (offset < CodeLength)
				return Code[offset];
			return MemoryByte(MemorySeed, address);
		}

		void Write(uint16_t address, uint8_t value) override { Record(0, address, value); }

		uint8_t ReadPort(uint16_t port) override
		{
			const uint8_t value = PortByte(MemorySeed, port);
			Record(2, port, value);
			return value;
		}

		void WritePort(uint16_t port, uint8_t value) override { Record(1, port, value); }
		uint8_t AcknowledgeInterrupt() override { return Vector; }

		void Record(uint8_t kind, uint16_t address, uint8_t value)
		{
			if (EventCount < c_MaxEvents)
				Events[EventCount] = { kind, address, value };
			EventCount++;
		}

		uint32_t MemorySeed = 0;
		uint16_t CodeAddress = 0;
		uint32_t CodeLength = 0;
		std::array<uint8_t, 4> Code{};
		uint8_t Vector = 0xFF;
		std::array<BusEvent, c_MaxEvents> Events{};
		uint32_t EventCount = 0;
	};

	struct VectorResult
	{
		std::array<uint16_t, 13> Registers{};	// AF BC DE HL AF' BC' DE' HL' IX IY SP PC WZ
		uint8_t I = 0;
		uint8_t R = 0;
		uint8_t FlipFlops = 0;	// IFF1 | IFF2 << 1 | IM << 2 | halted << 4 | EI pending << 5
		int32_t Cycles = 0;
		std::array<BusEvent, VectorBus::c_MaxEvents> Events{};
		uint32_t EventCount = 0;
	};

	std::array<uint16_t, 13> RegistersOf(const Z80State& state)
	{
		return { state.AF, state.BC, state.DE, state.HL, state.ShadowAF, state.ShadowBC, state.ShadowDE,
			state.ShadowHL, state.IX, state.IY, state.SP, state.PC, state.WZ };
	}

	uint8_t FlipFlopsOf(const Z80State& state)
	{
		return static_cast<uint8_t>((state.IFF1 ? 1 : 0) | (state.IFF2 ? 2 : 0) | (state.InterruptMode << 2)
			| (state.Halted ? 16 : 0) | (state.EIPending ? 32 : 0));
	}

	// Must stay identical to MakeCase in tools/GenerateZ80Vectors.py. `afOverride` (0..65535)
	// replaces AF for the exhaustive blocks.
	Z80State MakeCase(uint32_t seed, VectorGroup group, uint8_t opcode, int32_t afOverride, VectorBus& bus)
	{
		uint32_t rng = seed;
		const auto next = [&rng]()
		{
			rng ^= rng << 13;
			rng ^= rng >> 17;
			rng ^= rng << 5;
			return rng;
		};

		std::array<uint16_t, 13> registers{};
		for (uint16_t& value : registers)
			value = static_cast<uint16_t>(next() >> 8);

		Z80State state;
		state.I = static_cast<uint8_t>(next() >> 8);
		state.R = static_cast<uint8_t>(next() >> 8);
		const uint32_t misc = next();
		state.IFF1 = ((misc >> 8) & 1) != 0;
		state.IFF2 = ((misc >> 9) & 1) != 0;
		state.InterruptMode = static_cast<uint8_t>(((misc >> 10) & 0xFF) % 3);
		const uint8_t displacement = static_cast<uint8_t>(next() >> 8);
		const uint32_t memorySeed = next();

		switch ((next() >> 8) & 15)
		{
			case 0: registers[1] = 0x0001; break;
			case 1: registers[1] = static_cast<uint16_t>((registers[1] & 0x00FF) | 0x0100); break;
			case 2: registers[1] = 0x0000; break;
			case 3: registers[0] &= 0x00FF; break;
			case 4: registers[0] &= 0xFF00; break;
			case 5: registers[0] |= 0x00FF; break;
			case 6: registers[1] = 0x0002; break;
			case 7: registers[0] = static_cast<uint16_t>((registers[0] & 0x00FF) | (MemoryByte(memorySeed, registers[3]) << 8)); break;
			default: break;
		}

		bus = VectorBus();
		bus.MemorySeed = memorySeed;
		switch (group)
		{
			case VectorGroup::Base: bus.Code = { opcode }; bus.CodeLength = 1; break;
			case VectorGroup::CB: bus.Code = { 0xCB, opcode }; bus.CodeLength = 2; break;
			case VectorGroup::ED: bus.Code = { 0xED, opcode }; bus.CodeLength = 2; break;
			case VectorGroup::DD: bus.Code = { 0xDD, opcode }; bus.CodeLength = 2; break;
			case VectorGroup::FD: bus.Code = { 0xFD, opcode }; bus.CodeLength = 2; break;
			case VectorGroup::DDCB: bus.Code = { 0xDD, 0xCB, displacement, opcode }; bus.CodeLength = 4; break;
			case VectorGroup::FDCB: bus.Code = { 0xFD, 0xCB, displacement, opcode }; bus.CodeLength = 4; break;
			case VectorGroup::Interrupt:
				state.IFF1 = true;
				state.Halted = ((misc >> 18) & 1) != 0;
				if (state.InterruptMode == 2)
					bus.Vector = static_cast<uint8_t>(misc >> 19);
				// The generator keeps PC off ED bytes for this group (it explains why).
				while (MemoryByte(memorySeed, registers[11]) == 0xED)
					registers[11]++;
				break;
		}
		bus.CodeAddress = registers[11];

		if (afOverride >= 0)
			registers[0] = static_cast<uint16_t>(afOverride);

		state.AF = registers[0];
		state.BC = registers[1];
		state.DE = registers[2];
		state.HL = registers[3];
		state.ShadowAF = registers[4];
		state.ShadowBC = registers[5];
		state.ShadowDE = registers[6];
		state.ShadowHL = registers[7];
		state.IX = registers[8];
		state.IY = registers[9];
		state.SP = registers[10];
		state.PC = registers[11];
		state.WZ = registers[12];
		// The reference derives SCF/CCF's undocumented flags from A alone, which is the
		// hardware behaviour when the previous instruction modified the flags (Q == F).
		state.Q = static_cast<uint8_t>(state.AF);
		return state;
	}

	VectorResult RunCase(const Z80State& initial, VectorGroup group, VectorBus& bus)
	{
		Z80 cpu(bus);
		cpu.SetState(initial);
		cpu.SetInterruptLine(group == VectorGroup::Interrupt);

		// A DD/FD prefix that is followed by another prefix is a step of its own; the reference
		// result is taken after the instruction the chain finally applies to.
		VectorResult result;
		int32_t steps = 0;
		do
		{
			result.Cycles += cpu.Step();
		} while (cpu.GetState().PrefixPending && ++steps < 256);

		const Z80State& state = cpu.GetState();
		result.Registers = RegistersOf(state);
		result.I = state.I;
		result.R = state.R;
		result.FlipFlops = FlipFlopsOf(state);
		result.Events = bus.Events;
		result.EventCount = bus.EventCount;
		return result;
	}

	bool LoadFile(const std::string& name, std::vector<uint8_t>& data)
	{
		std::ifstream file(std::string(SS_TEST_DATA_DIR) + "/Z80/" + name, std::ios::binary);
		if (!file)
			return false;
		data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		return true;
	}

	class ByteReader
	{
	public:
		explicit ByteReader(const std::vector<uint8_t>& data)
			: m_Data(data)
		{
		}

		uint8_t U8()
		{
			if (m_Position >= m_Data.size())
			{
				m_Overrun = true;
				return 0;
			}
			return m_Data[m_Position++];
		}

		uint16_t U16()
		{
			const uint8_t low = U8();
			return static_cast<uint16_t>(low | (U8() << 8));
		}

		uint32_t U32()
		{
			const uint16_t low = U16();
			return low | (static_cast<uint32_t>(U16()) << 16);
		}

		bool AtEnd() const { return m_Position == m_Data.size(); }
		bool Overrun() const { return m_Overrun; }
	private:
		const std::vector<uint8_t>& m_Data;
		size_t m_Position = 0;
		bool m_Overrun = false;
	};

	std::string DescribeEvents(const std::array<BusEvent, VectorBus::c_MaxEvents>& events, uint32_t count)
	{
		static constexpr const char* c_Kinds[3] = { "write", "out", "in" };
		std::string text;
		for (uint32_t i = 0; i < count && i < VectorBus::c_MaxEvents; i++)
			text += std::format(" {}({:04X})={:02X}", c_Kinds[events[i].Kind % 3], events[i].Address, events[i].Value);
		return text.empty() ? " none" : text;
	}

	std::string DescribeMismatch(const Z80State& initial, const VectorResult& expected, const VectorResult& actual)
	{
		static constexpr const char* c_Names[13] = { "AF", "BC", "DE", "HL", "AF'", "BC'", "DE'", "HL'", "IX", "IY", "SP", "PC", "WZ" };
		const std::array<uint16_t, 13> before = RegistersOf(initial);
		std::string text;
		for (size_t i = 0; i < 13; i++)
		{
			if (expected.Registers[i] != actual.Registers[i])
				text += std::format(" {} {:04X}->{:04X} (expected {:04X})", c_Names[i], before[i], actual.Registers[i], expected.Registers[i]);
		}
		if (expected.I != actual.I)
			text += std::format(" I {:02X} (expected {:02X})", actual.I, expected.I);
		if (expected.R != actual.R)
			text += std::format(" R {:02X}->{:02X} (expected {:02X})", initial.R, actual.R, expected.R);
		if (expected.FlipFlops != actual.FlipFlops)
			text += std::format(" flip-flops {:02X} (expected {:02X})", actual.FlipFlops, expected.FlipFlops);
		if (expected.Cycles != actual.Cycles)
			text += std::format(" T-states {} (expected {})", actual.Cycles, expected.Cycles);
		if (expected.EventCount != actual.EventCount || expected.Events != actual.Events)
		{
			text += " bus:" + DescribeEvents(actual.Events, actual.EventCount)
				+ " (expected:" + DescribeEvents(expected.Events, expected.EventCount) + ")";
		}
		return text;
	}

	bool SameResult(const VectorResult& a, const VectorResult& b)
	{
		return a.Registers == b.Registers && a.I == b.I && a.R == b.R && a.FlipFlops == b.FlipFlops
			&& a.Cycles == b.Cycles && a.EventCount == b.EventCount && a.Events == b.Events;
	}

	// Replays one detailed vector file. Returns the number of cases, or -1 if the file is unusable.
	int32_t ReplayVectorFile(const char* name, VectorGroup group, uint32_t& failures, std::string& report)
	{
		std::vector<uint8_t> data;
		if (!LoadFile(name, data))
			return -1;

		ByteReader reader(data);
		if (reader.U32() != 0x385A5353u /* "SSZ8" */ || reader.U8() != 1 || reader.U8() != static_cast<uint8_t>(group))
			return -1;
		reader.U16();
		const uint32_t caseCount = reader.U32();

		std::array<uint8_t, 256> failuresPerOpcode{};
		for (uint32_t index = 0; index < caseCount; index++)
		{
			const uint32_t seed = reader.U32();
			const uint8_t opcode = reader.U8();
			const uint16_t mask = reader.U16();

			VectorBus bus;
			const Z80State initial = MakeCase(seed, group, opcode, -1, bus);

			VectorResult expected;
			expected.Registers = RegistersOf(initial);
			for (uint32_t bit = 0; bit < 13; bit++)
			{
				if (mask & (1u << bit))
					expected.Registers[bit] = reader.U16();
			}
			expected.R = reader.U8();
			expected.I = initial.I;
			expected.FlipFlops = FlipFlopsOf(initial);
			if (mask & (1u << 13))
			{
				expected.I = reader.U8();
				expected.FlipFlops = reader.U8();
			}
			expected.Cycles = reader.U8();
			expected.EventCount = reader.U8();
			for (uint32_t i = 0; i < expected.EventCount; i++)
			{
				BusEvent event;
				event.Kind = reader.U8();
				event.Address = reader.U16();
				event.Value = reader.U8();
				if (i < VectorBus::c_MaxEvents)
					expected.Events[i] = event;
			}
			if (reader.Overrun())
				return -1;

			const VectorResult actual = RunCase(initial, group, bus);
			if (!SameResult(expected, actual))
			{
				// Keep the report readable: a couple of examples per opcode.
				if (failuresPerOpcode[opcode]++ < 2 && failures < 200)
					report += std::format("\n  {} opcode {:02X} seed {:08X}:{}", name, opcode, seed, DescribeMismatch(initial, expected, actual));
				failures++;
			}
		}
		return reader.AtEnd() ? static_cast<int32_t>(caseCount) : -1;
	}

	void CheckVectorFile(const char* name, VectorGroup group, int32_t expectedCases)
	{
		uint32_t failures = 0;
		std::string report;
		const int32_t cases = ReplayVectorFile(name, group, failures, report);
		INFO("first mismatches:" << report);
		CHECK(cases == expectedCases);
		CHECK(failures == 0);
	}

	uint32_t Fnv1a(uint32_t hash, uint8_t byte)
	{
		return (hash ^ byte) * 0x01000193u;
	}

	uint32_t HashResult(uint32_t hash, const VectorResult& result)
	{
		for (uint16_t value : result.Registers)
		{
			hash = Fnv1a(hash, static_cast<uint8_t>(value));
			hash = Fnv1a(hash, static_cast<uint8_t>(value >> 8));
		}
		hash = Fnv1a(hash, result.I);
		hash = Fnv1a(hash, result.R);
		hash = Fnv1a(hash, result.FlipFlops);
		hash = Fnv1a(hash, static_cast<uint8_t>(result.Cycles));
		hash = Fnv1a(hash, static_cast<uint8_t>(result.EventCount));
		for (uint32_t i = 0; i < result.EventCount && i < VectorBus::c_MaxEvents; i++)
		{
			hash = Fnv1a(hash, result.Events[i].Kind);
			hash = Fnv1a(hash, static_cast<uint8_t>(result.Events[i].Address));
			hash = Fnv1a(hash, static_cast<uint8_t>(result.Events[i].Address >> 8));
			hash = Fnv1a(hash, result.Events[i].Value);
		}
		return hash;
	}
}

TEST_CASE("Z80 matches the reference emulator on every unprefixed opcode")
{
	CheckVectorFile("Base.vec", VectorGroup::Base, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on every CB-prefixed opcode")
{
	CheckVectorFile("CB.vec", VectorGroup::CB, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on every ED-prefixed opcode, documented or not")
{
	CheckVectorFile("ED.vec", VectorGroup::ED, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on every DD-prefixed opcode")
{
	CheckVectorFile("DD.vec", VectorGroup::DD, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on every FD-prefixed opcode")
{
	CheckVectorFile("FD.vec", VectorGroup::FD, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on every DDCB-prefixed opcode")
{
	CheckVectorFile("DDCB.vec", VectorGroup::DDCB, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on every FDCB-prefixed opcode")
{
	CheckVectorFile("FDCB.vec", VectorGroup::FDCB, 256 * 48);
}

TEST_CASE("Z80 matches the reference emulator on maskable interrupt entry in IM 0, 1 and 2")
{
	CheckVectorFile("Interrupt.vec", VectorGroup::Interrupt, 1200);
}

TEST_CASE("Z80 matches the reference emulator's checksums over thousands of cases per opcode")
{
	std::vector<uint8_t> data;
	REQUIRE(LoadFile("Checksums.vec", data));
	ByteReader reader(data);
	REQUIRE(reader.U32() == 0x435A5353u /* "SSZC" */);
	REQUIRE(reader.U8() == 1);
	reader.U8();
	reader.U16();
	const uint32_t blockCount = reader.U32();
	// One block per opcode of the seven tables, one for interrupts, nine exhaustive-AF blocks.
	CHECK(blockCount == 7 * 256 + 1 + 9);

	uint64_t totalCases = 0;
	uint32_t exhaustiveBlocks = 0;
	uint32_t failedBlocks = 0;
	std::string report;
	for (uint32_t block = 0; block < blockCount; block++)
	{
		const uint8_t group = reader.U8();
		const uint8_t opcode = reader.U8();
		const uint8_t mode = reader.U8();
		reader.U8();
		const uint32_t firstIndex = reader.U32();
		const uint32_t count = reader.U32();
		const uint32_t expectedHash = reader.U32();
		REQUIRE_FALSE(reader.Overrun());
		REQUIRE(group <= static_cast<uint8_t>(VectorGroup::Interrupt));
		REQUIRE(count <= 0x10000);

		uint32_t hash = 0x811C9DC5u;
		for (uint32_t i = 0; i < count; i++)
		{
			VectorBus bus;
			const VectorGroup vectorGroup = static_cast<VectorGroup>(group);
			const Z80State initial = MakeCase(CaseSeed(group, opcode, firstIndex + i), vectorGroup, opcode,
				mode == 1 ? static_cast<int32_t>(i) : -1, bus);
			hash = HashResult(hash, RunCase(initial, vectorGroup, bus));
		}

		totalCases += count;
		exhaustiveBlocks += mode == 1 ? 1 : 0;
		if (hash != expectedHash)
		{
			if (failedBlocks < 40)
				report += std::format(" [group {} opcode {:02X} mode {}]", group, opcode, mode);
			failedBlocks++;
		}
	}

	INFO("blocks with a wrong checksum:" << report);
	CHECK(reader.AtEnd());
	CHECK(failedBlocks == 0);
	CHECK(exhaustiveBlocks == 9);
	CHECK(totalCases == 7ull * 256 * 4000 + 40000 + 9ull * 65536);
}

// --- Hand-written cases ------------------------------------------------------------------------

TEST_CASE("Z80 reset clears PC, I, R and the interrupt state and sets the other registers to FFFF")
{
	Machine machine{ 0xFB, 0xED, 0x5E, 0x3E, 0x12 };	// EI / IM 2 / LD A,12h
	machine.Steps(3);
	machine.Cpu.SetInterruptLine(true);
	machine.Cpu.TriggerNMI();
	const uint64_t cyclesBefore = machine.Cpu.GetTotalCycles();

	machine.Cpu.Reset();

	const Z80State& state = machine.State();
	CHECK(state.PC == 0x0000);
	CHECK(state.I == 0x00);
	CHECK(state.R == 0x00);
	CHECK_FALSE(state.IFF1);
	CHECK_FALSE(state.IFF2);
	CHECK(state.InterruptMode == 0);
	CHECK_FALSE(state.Halted);
	CHECK_FALSE(state.NMIPending);
	CHECK(state.AF == 0xFFFF);
	CHECK(state.SP == 0xFFFF);
	CHECK_FALSE(machine.Cpu.GetInterruptLine());
	CHECK(machine.Cpu.GetTotalCycles() == cyclesBefore);
	CHECK(state == Z80State());
}

TEST_CASE("Z80 8-bit loads move data between registers, immediates and memory")
{
	Machine machine{
		0x06, 0x12,			// LD B,12h
		0x48,				// LD C,B
		0x21, 0x00, 0x80,	// LD HL,8000h
		0x70,				// LD (HL),B
		0x56,				// LD D,(HL)
		0x36, 0x34,			// LD (HL),34h
		0x3A, 0x00, 0x80,	// LD A,(8000h)
		0x32, 0x01, 0x80,	// LD (8001h),A
		0x01, 0x01, 0x80,	// LD BC,8001h
		0x0A,				// LD A,(BC)
		0x11, 0x02, 0x80,	// LD DE,8002h
		0x12,				// LD (DE),A
		0x1A,				// LD A,(DE)
	};
	CHECK(machine.Steps(13) == 7 + 4 + 10 + 7 + 7 + 10 + 13 + 13 + 10 + 7 + 10 + 7 + 7);
	CHECK(machine.Bus.Memory[0x8000] == 0x34);
	CHECK(machine.Bus.Memory[0x8001] == 0x34);
	CHECK(machine.Bus.Memory[0x8002] == 0x34);
	CHECK(machine.A() == 0x34);
	CHECK(machine.State().BC == 0x8001);
	CHECK(machine.State().DE == 0x8002);
	// Loads never touch the flags.
	CHECK(machine.F() == 0x00);
}

TEST_CASE("Z80 16-bit loads, stack operations and exchanges")
{
	Machine machine{
		0x31, 0x00, 0x90,		// LD SP,9000h
		0x01, 0x34, 0x12,		// LD BC,1234h
		0xC5,					// PUSH BC
		0xD1,					// POP DE
		0xED, 0x53, 0x00, 0x80,	// LD (8000h),DE
		0x2A, 0x00, 0x80,		// LD HL,(8000h)
		0x22, 0x02, 0x80,		// LD (8002h),HL
		0xED, 0x7B, 0x02, 0x80,	// LD SP,(8002h)
		0xEB,					// EX DE,HL
		0xD9,					// EXX
		0x21, 0x78, 0x56,		// LD HL,5678h
		0xD9,					// EXX
		0xF9,					// LD SP,HL
	};
	CHECK(machine.Steps(4) == 10 + 10 + 11 + 10);
	CHECK(machine.State().DE == 0x1234);
	CHECK(machine.State().SP == 0x9000);
	// PUSH stores the high byte at SP-1 and the low byte at SP-2.
	CHECK(machine.Bus.Memory[0x8FFF] == 0x12);
	CHECK(machine.Bus.Memory[0x8FFE] == 0x34);

	CHECK(machine.Steps(4) == 20 + 16 + 16 + 20);
	CHECK(machine.Bus.Memory[0x8002] == 0x34);
	CHECK(machine.Bus.Memory[0x8003] == 0x12);
	CHECK(machine.State().SP == 0x1234);

	CHECK(machine.Steps(5) == 4 + 4 + 10 + 4 + 6);
	CHECK(machine.State().HL == 0x1234);
	CHECK(machine.State().ShadowHL == 0x5678);
	CHECK(machine.State().SP == 0x1234);
}

TEST_CASE("Z80 EX AF,AF' and PUSH/POP AF move the flags without changing them")
{
	Machine machine{ 0x08, 0xF5, 0x08, 0xF1 };	// EX AF,AF' / PUSH AF / EX AF,AF' / POP AF
	Z80State state = machine.Edit();
	state.AF = 0x12FF;
	state.ShadowAF = 0x3400;
	machine.Cpu.SetState(state);
	machine.Steps(1);
	CHECK(machine.State().AF == 0x3400);
	CHECK(machine.State().ShadowAF == 0x12FF);
	machine.Steps(1);
	CHECK(machine.Bus.Memory[0xEFFF] == 0x34);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x00);
	machine.Steps(2);
	CHECK(machine.State().AF == 0x3400);
	CHECK(machine.State().ShadowAF == 0x3400);
	CHECK(machine.State().SP == 0xF000);
}

TEST_CASE("Z80 EX (SP),HL swaps HL with the word on the stack in 19 T-states")
{
	Machine machine{ 0xE3 };
	Z80State state = machine.Edit();
	state.HL = 0x1234;
	state.SP = 0x8000;
	machine.Cpu.SetState(state);
	machine.Bus.Load(0x8000, { 0x78, 0x56 });

	CHECK(machine.Steps(1) == 19);
	CHECK(machine.State().HL == 0x5678);
	CHECK(machine.Bus.Memory[0x8000] == 0x34);
	CHECK(machine.Bus.Memory[0x8001] == 0x12);
	CHECK(machine.State().SP == 0x8000);
	CHECK(machine.State().WZ == 0x5678);
}

TEST_CASE("ADD and ADC set sign, zero, half carry, overflow and carry")
{
	struct Case
	{
		uint8_t Opcode, A, Operand, FlagsIn, Result, FlagsOut;
	};
	const Case cases[] = {
		{ 0xC6, 0x7F, 0x01, 0x00, 0x80, c_FlagS | c_FlagH | c_FlagPV },
		{ 0xC6, 0xFF, 0x01, 0x00, 0x00, c_FlagZ | c_FlagH | c_FlagC },
		{ 0xC6, 0x20, 0x08, 0xFF, 0x28, c_FlagY | c_FlagX },
		{ 0xC6, 0x80, 0x80, 0x00, 0x00, c_FlagZ | c_FlagPV | c_FlagC },
		{ 0xC6, 0x01, 0x01, 0x01, 0x02, 0x00 },							// ADD ignores carry in
		{ 0xCE, 0x0F, 0x00, 0x01, 0x10, c_FlagH },						// ADC adds it
		{ 0xCE, 0xFF, 0xFF, 0x01, 0xFF, c_FlagS | c_FlagH | c_FlagC | c_FlagY | c_FlagX },
		{ 0xCE, 0x7F, 0x00, 0x01, 0x80, c_FlagS | c_FlagH | c_FlagPV },
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.A);
		CAPTURE(test.Operand);
		Machine machine{ test.Opcode, test.Operand };
		machine.SetAF(test.A, test.FlagsIn);
		CHECK(machine.Steps(1) == 7);
		CHECK(machine.A() == test.Result);
		CHECK(machine.F() == test.FlagsOut);
	}
}

TEST_CASE("SUB, SBC and CP set the subtract flag and borrow; CP takes bits 3 and 5 from its operand")
{
	struct Case
	{
		uint8_t Opcode, A, Operand, FlagsIn, Result, FlagsOut;
	};
	const Case cases[] = {
		{ 0xD6, 0x00, 0x01, 0x00, 0xFF, c_FlagS | c_FlagH | c_FlagN | c_FlagC | c_FlagY | c_FlagX },
		{ 0xD6, 0x80, 0x01, 0x00, 0x7F, c_FlagH | c_FlagPV | c_FlagN | c_FlagY | c_FlagX },
		{ 0xD6, 0x42, 0x42, 0x01, 0x00, c_FlagZ | c_FlagN },
		{ 0xDE, 0x10, 0x0F, 0x01, 0x00, c_FlagZ | c_FlagH | c_FlagN },
		{ 0xDE, 0x00, 0x00, 0x01, 0xFF, c_FlagS | c_FlagH | c_FlagN | c_FlagC | c_FlagY | c_FlagX },
		{ 0xFE, 0x40, 0x28, 0x00, 0x40, c_FlagH | c_FlagN | c_FlagY | c_FlagX },	// result 18h, X/Y from 28h
		{ 0xFE, 0x28, 0x28, 0x00, 0x28, c_FlagZ | c_FlagN | c_FlagY | c_FlagX },
		{ 0xFE, 0x3F, 0x40, 0x00, 0x3F, c_FlagS | c_FlagN | c_FlagC },				// result FFh, X/Y from 40h
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.A);
		CAPTURE(test.Operand);
		Machine machine{ test.Opcode, test.Operand };
		machine.SetAF(test.A, test.FlagsIn);
		machine.Steps(1);
		CHECK(machine.A() == test.Result);
		CHECK(machine.F() == test.FlagsOut);
	}
}

TEST_CASE("AND, XOR and OR set parity; AND sets half carry and all three clear carry")
{
	struct Case
	{
		uint8_t Opcode, A, Operand, Result, FlagsOut;
	};
	const Case cases[] = {
		{ 0xE6, 0xF0, 0x3C, 0x30, c_FlagH | c_FlagPV | c_FlagY },
		{ 0xE6, 0x0F, 0xF0, 0x00, c_FlagZ | c_FlagH | c_FlagPV },
		{ 0xEE, 0x55, 0x55, 0x00, c_FlagZ | c_FlagPV },
		{ 0xEE, 0x80, 0x01, 0x81, c_FlagS | c_FlagPV },
		{ 0xF6, 0x80, 0x03, 0x83, c_FlagS },
		{ 0xF6, 0x08, 0x20, 0x28, c_FlagPV | c_FlagY | c_FlagX },
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.A);
		Machine machine{ test.Opcode, test.Operand };
		machine.SetAF(test.A, 0xFF);
		machine.Steps(1);
		CHECK(machine.A() == test.Result);
		CHECK(machine.F() == test.FlagsOut);
	}
}

TEST_CASE("The ALU instructions take register, (HL) and indexed operands")
{
	Machine machine{
		0x80,				// ADD A,B
		0x86,				// ADD A,(HL)
		0xDD, 0x86, 0x02,	// ADD A,(IX+2)
		0xFD, 0x96, 0xFF,	// SUB (IY-1)
		0xDD, 0x84,			// ADD A,IXH
		0xFD, 0x85,			// ADD A,IYL
	};
	Z80State state = machine.Edit();
	state.AF = 0x0100;
	state.BC = 0x0200;
	state.HL = 0x8000;
	state.IX = 0x8000;
	state.IY = 0x8002;
	machine.Cpu.SetState(state);
	machine.Bus.Load(0x8000, { 0x04, 0x08, 0x10 });

	CHECK(machine.Steps(1) == 4);
	CHECK(machine.A() == 0x03);
	CHECK(machine.Steps(1) == 7);
	CHECK(machine.A() == 0x07);
	CHECK(machine.Steps(1) == 19);
	CHECK(machine.A() == 0x17);
	CHECK(machine.State().WZ == 0x8002);
	CHECK(machine.Steps(1) == 19);
	CHECK(machine.A() == 0x0F);
	CHECK(machine.State().WZ == 0x8001);
	CHECK(machine.Steps(1) == 8);
	CHECK(machine.A() == 0x8F);
	CHECK(machine.Steps(1) == 8);
	CHECK(machine.A() == 0x91);
}

TEST_CASE("INC and DEC leave carry alone and flag overflow at 7F/80")
{
	struct Case
	{
		uint8_t Opcode, Value, FlagsIn, Result, FlagsOut;
	};
	const Case cases[] = {
		{ 0x3C, 0x7F, 0x01, 0x80, c_FlagS | c_FlagH | c_FlagPV | c_FlagC },
		{ 0x3C, 0xFF, 0x00, 0x00, c_FlagZ | c_FlagH },
		{ 0x3C, 0x27, 0xFF, 0x28, c_FlagY | c_FlagX | c_FlagC },
		{ 0x3D, 0x80, 0x01, 0x7F, c_FlagH | c_FlagPV | c_FlagN | c_FlagY | c_FlagX | c_FlagC },
		{ 0x3D, 0x01, 0x00, 0x00, c_FlagZ | c_FlagN },
		{ 0x3D, 0x00, 0x00, 0xFF, c_FlagS | c_FlagH | c_FlagN | c_FlagY | c_FlagX },
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.Value);
		Machine machine{ test.Opcode };
		machine.SetAF(test.Value, test.FlagsIn);
		CHECK(machine.Steps(1) == 4);
		CHECK(machine.A() == test.Result);
		CHECK(machine.F() == test.FlagsOut);
	}
}

TEST_CASE("INC and DEC work on memory through (HL) and (IX+d) with the documented timing")
{
	Machine machine{ 0x34, 0x35, 0xDD, 0x34, 0x7F, 0xFD, 0x35, 0x80 };	// INC (HL) / DEC (HL) / INC (IX+7Fh) / DEC (IY-80h)
	Z80State state = machine.Edit();
	state.HL = 0x8000;
	state.IX = 0x8000;
	state.IY = 0x8100;
	machine.Cpu.SetState(state);
	machine.Bus.Memory[0x8000] = 0x0F;
	machine.Bus.Memory[0x807F] = 0xFF;
	machine.Bus.Memory[0x8080] = 0x01;

	CHECK(machine.Steps(1) == 11);
	CHECK(machine.Bus.Memory[0x8000] == 0x10);
	CHECK(machine.F() == c_FlagH);
	CHECK(machine.Steps(1) == 11);
	CHECK(machine.Bus.Memory[0x8000] == 0x0F);
	CHECK(machine.F() == (c_FlagH | c_FlagN | c_FlagX));
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x807F] == 0x00);
	CHECK(machine.F() == (c_FlagZ | c_FlagH));
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8080] == 0x00);
	CHECK(machine.F() == (c_FlagZ | c_FlagN));
}

TEST_CASE("DAA corrects the accumulator after BCD addition and subtraction")
{
	// 15 + 27 = 42
	Machine add{ 0x3E, 0x15, 0xC6, 0x27, 0x27 };
	add.Steps(3);
	CHECK(add.A() == 0x42);
	CHECK(add.F() == (c_FlagH | c_FlagPV));

	// 42 - 15 = 27
	Machine subtract{ 0x3E, 0x42, 0xD6, 0x15, 0x27 };
	subtract.Steps(3);
	CHECK(subtract.A() == 0x27);
	CHECK(subtract.F() == (c_FlagN | c_FlagPV | c_FlagY));

	// 99 + 01 = 100: wraps to 00 with carry
	Machine wrap{ 0x3E, 0x99, 0xC6, 0x01, 0x27 };
	wrap.Steps(3);
	CHECK(wrap.A() == 0x00);
	CHECK(wrap.F() == (c_FlagZ | c_FlagH | c_FlagPV | c_FlagC));
}

TEST_CASE("CPL inverts A and sets H and N; NEG negates A, including through its undocumented mirrors")
{
	Machine complement{ 0x2F };
	complement.SetAF(0x5A, c_FlagC | c_FlagZ);
	complement.Steps(1);
	CHECK(complement.A() == 0xA5);
	CHECK(complement.F() == (c_FlagZ | c_FlagH | c_FlagN | c_FlagY | c_FlagC));

	for (uint8_t opcode : { 0x44, 0x4C, 0x54, 0x5C, 0x64, 0x6C, 0x74, 0x7C })
	{
		CAPTURE(opcode);
		Machine negate{ 0xED, opcode };
		negate.SetAF(0x01, 0x00);
		CHECK(negate.Steps(1) == 8);
		CHECK(negate.A() == 0xFF);
		CHECK(negate.F() == (c_FlagS | c_FlagH | c_FlagN | c_FlagC | c_FlagY | c_FlagX));
	}

	Machine overflow{ 0xED, 0x44 };
	overflow.SetAF(0x80, 0x00);
	overflow.Steps(1);
	CHECK(overflow.A() == 0x80);
	CHECK(overflow.F() == (c_FlagS | c_FlagPV | c_FlagN | c_FlagC));
}

TEST_CASE("ADD HL,rp keeps S, Z and P/V and reports carry out of bits 11 and 15")
{
	Machine machine{ 0x09, 0x19, 0x29, 0x39 };	// ADD HL,BC / ADD HL,DE / ADD HL,HL / ADD HL,SP
	Z80State state = machine.Edit();
	state.AF = 0x00C4 | c_FlagN;
	state.Q = static_cast<uint8_t>(state.AF);
	state.HL = 0x0FFF;
	state.BC = 0x0001;
	state.DE = 0xF000;
	state.SP = 0x0800;
	machine.Cpu.SetState(state);

	CHECK(machine.Steps(1) == 11);
	CHECK(machine.State().HL == 0x1000);
	CHECK(machine.F() == (c_FlagS | c_FlagZ | c_FlagPV | c_FlagH));
	CHECK(machine.State().WZ == 0x1000);

	machine.Steps(1);
	CHECK(machine.State().HL == 0x0000);
	CHECK(machine.F() == (c_FlagS | c_FlagZ | c_FlagPV | c_FlagC));

	state = machine.Edit();
	state.HL = 0x1400;
	machine.Cpu.SetState(state);
	machine.Steps(1);
	CHECK(machine.State().HL == 0x2800);
	CHECK(machine.F() == (c_FlagS | c_FlagZ | c_FlagPV | c_FlagY | c_FlagX));

	machine.Steps(1);
	CHECK(machine.State().HL == 0x3000);
	CHECK(machine.F() == (c_FlagS | c_FlagZ | c_FlagPV | c_FlagH | c_FlagY));
}

TEST_CASE("ADC HL,rp and SBC HL,rp set every flag from the 16-bit result")
{
	struct Case
	{
		uint8_t Opcode;
		uint16_t HL, BC;
		uint8_t FlagsIn;
		uint16_t Result;
		uint8_t FlagsOut;
	};
	const Case cases[] = {
		{ 0x4A, 0x7FFF, 0x0000, 0x01, 0x8000, c_FlagS | c_FlagH | c_FlagPV },
		{ 0x4A, 0xFFFF, 0x0001, 0x00, 0x0000, c_FlagZ | c_FlagH | c_FlagC },
		{ 0x4A, 0x1000, 0x1800, 0xFE, 0x2800, c_FlagY | c_FlagX },
		{ 0x42, 0x0000, 0x0001, 0x00, 0xFFFF, c_FlagS | c_FlagH | c_FlagN | c_FlagC | c_FlagY | c_FlagX },
		{ 0x42, 0x8000, 0x0001, 0x00, 0x7FFF, c_FlagH | c_FlagPV | c_FlagN | c_FlagY | c_FlagX },
		{ 0x42, 0x0005, 0x0005, 0x00, 0x0000, c_FlagZ | c_FlagN },
		{ 0x42, 0x0005, 0x0004, 0x01, 0x0000, c_FlagZ | c_FlagN },
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.HL);
		Machine machine{ 0xED, test.Opcode };
		Z80State state = machine.Edit();
		state.AF = test.FlagsIn;
		state.HL = test.HL;
		state.BC = test.BC;
		machine.Cpu.SetState(state);
		CHECK(machine.Steps(1) == 15);
		CHECK(machine.State().HL == test.Result);
		CHECK(machine.F() == test.FlagsOut);
		CHECK(machine.State().WZ == static_cast<uint16_t>(test.HL + 1));
	}
}

TEST_CASE("16-bit INC and DEC take 6 T-states and do not affect the flags")
{
	Machine machine{ 0x03, 0x1B, 0x23, 0x3B, 0xDD, 0x23, 0xFD, 0x2B };	// INC BC / DEC DE / INC HL / DEC SP / INC IX / DEC IY
	Z80State state = machine.Edit();
	state.AF = 0x00FF;
	state.BC = 0xFFFF;
	state.SP = 0x0000;
	state.IX = 0x00FF;
	machine.Cpu.SetState(state);
	CHECK(machine.Steps(4) == 24);
	CHECK(machine.Steps(2) == 20);
	CHECK(machine.State().BC == 0x0000);
	CHECK(machine.State().DE == 0xFFFF);
	CHECK(machine.State().HL == 0x0001);
	CHECK(machine.State().SP == 0xFFFF);
	CHECK(machine.State().IX == 0x0100);
	CHECK(machine.State().IY == 0xFFFF);
	CHECK(machine.F() == 0xFF);
}

TEST_CASE("RLCA, RRCA, RLA and RRA rotate A and keep S, Z and P/V")
{
	struct Case
	{
		uint8_t Opcode, A, FlagsIn, Result, FlagsOut;
	};
	const Case cases[] = {
		{ 0x07, 0x81, 0xFF, 0x03, c_FlagS | c_FlagZ | c_FlagPV | c_FlagC },
		{ 0x07, 0x14, 0x00, 0x28, c_FlagY | c_FlagX },
		{ 0x0F, 0x01, 0x00, 0x80, c_FlagC },
		{ 0x17, 0x80, 0x00, 0x00, c_FlagC },	// zero result does not set Z
		{ 0x17, 0x00, 0x01, 0x01, 0x00 },
		{ 0x1F, 0x01, 0x01, 0x80, c_FlagC },
		{ 0x1F, 0x02, 0x00, 0x01, 0x00 },
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.A);
		Machine machine{ test.Opcode };
		machine.SetAF(test.A, test.FlagsIn);
		CHECK(machine.Steps(1) == 4);
		CHECK(machine.A() == test.Result);
		CHECK(machine.F() == test.FlagsOut);
	}
}

TEST_CASE("The CB shifts and rotates, including the undocumented SLL, set S, Z, parity and carry")
{
	struct Case
	{
		uint8_t Opcode, Value, FlagsIn, Result, FlagsOut;
	};
	const Case cases[] = {
		{ 0x00, 0x80, 0x00, 0x01, c_FlagC },							// RLC B
		{ 0x08, 0x01, 0x00, 0x80, c_FlagS | c_FlagC },					// RRC B
		{ 0x10, 0x80, 0x01, 0x01, c_FlagC },							// RL B
		{ 0x18, 0x00, 0x01, 0x80, c_FlagS },							// RR B
		{ 0x20, 0x80, 0x00, 0x00, c_FlagZ | c_FlagPV | c_FlagC },		// SLA B
		{ 0x28, 0x81, 0x00, 0xC0, c_FlagS | c_FlagPV | c_FlagC },		// SRA B
		{ 0x30, 0x80, 0x00, 0x01, c_FlagC },							// SLL B
		{ 0x30, 0x00, 0x01, 0x01, 0x00 },								// SLL B
		{ 0x38, 0x01, 0x00, 0x00, c_FlagZ | c_FlagPV | c_FlagC },		// SRL B
		{ 0x38, 0x50, 0xFF, 0x28, c_FlagPV | c_FlagY | c_FlagX },		// SRL B
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Opcode);
		CAPTURE(test.Value);
		Machine machine{ 0xCB, test.Opcode };
		Z80State state = machine.Edit();
		state.AF = test.FlagsIn;
		state.BC = static_cast<uint16_t>(test.Value << 8);
		machine.Cpu.SetState(state);
		CHECK(machine.Steps(1) == 8);
		CHECK((machine.State().BC >> 8) == test.Result);
		CHECK(machine.F() == test.FlagsOut);
	}
}

TEST_CASE("CB shifts work on (HL) in 15 T-states and on (IX+d) in 23")
{
	Machine machine{ 0xCB, 0x06, 0xDD, 0xCB, 0x01, 0x3E, 0xFD, 0xCB, 0xFE, 0x16 };	// RLC (HL) / SRL (IX+1) / RL (IY-2)
	Z80State state = machine.Edit();
	state.HL = 0x8000;
	state.IX = 0x8000;
	state.IY = 0x8004;
	machine.Cpu.SetState(state);
	machine.Bus.Load(0x8000, { 0x81, 0x02, 0x80 });

	CHECK(machine.Steps(1) == 15);
	CHECK(machine.Bus.Memory[0x8000] == 0x03);
	CHECK(machine.F() == (c_FlagPV | c_FlagC));
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8001] == 0x01);
	CHECK(machine.F() == 0x00);
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8002] == 0x00);
	CHECK(machine.F() == (c_FlagZ | c_FlagPV | c_FlagC));
	CHECK(machine.State().WZ == 0x8002);
}

TEST_CASE("RLD and RRD rotate BCD digits between A and (HL)")
{
	Machine machine{ 0xED, 0x6F, 0xED, 0x67 };	// RLD / RRD
	Z80State state = machine.Edit();
	state.AF = 0x7A01;
	state.HL = 0x8000;
	machine.Cpu.SetState(state);
	machine.Bus.Memory[0x8000] = 0x31;

	CHECK(machine.Steps(1) == 18);
	CHECK(machine.A() == 0x73);
	CHECK(machine.Bus.Memory[0x8000] == 0x1A);
	CHECK(machine.F() == (c_FlagY | c_FlagC));
	CHECK(machine.State().WZ == 0x8001);

	CHECK(machine.Steps(1) == 18);
	CHECK(machine.A() == 0x7A);
	CHECK(machine.Bus.Memory[0x8000] == 0x31);
	CHECK(machine.F() == (c_FlagY | c_FlagX | c_FlagC));
}

TEST_CASE("BIT reports the tested bit in Z and P/V and takes bits 3 and 5 from the register")
{
	Machine set{ 0xCB, 0x7F };	// BIT 7,A
	set.SetAF(0x80, c_FlagC | c_FlagN);
	CHECK(set.Steps(1) == 8);
	CHECK(set.F() == (c_FlagS | c_FlagH | c_FlagC));
	CHECK(set.A() == 0x80);

	Machine clear{ 0xCB, 0x40 };	// BIT 0,B
	Z80State state = clear.Edit();
	state.BC = 0xFE00;
	clear.Cpu.SetState(state);
	clear.Steps(1);
	CHECK(clear.F() == (c_FlagZ | c_FlagPV | c_FlagH | c_FlagY | c_FlagX));
}

TEST_CASE("BIT n,(HL) takes bits 3 and 5 from MEMPTR and BIT n,(IX+d) from the address high byte")
{
	// LD A,(2700h) leaves MEMPTR at 2701h; LD A,(1000h) leaves it at 1001h.
	Machine memptr{ 0x3A, 0x00, 0x27, 0xCB, 0x5E, 0x3A, 0x00, 0x10, 0xCB, 0x5E };
	Z80State state = memptr.Edit();
	state.HL = 0x8000;
	memptr.Cpu.SetState(state);
	memptr.Bus.Memory[0x8000] = 0x08;
	memptr.Steps(1);
	CHECK(memptr.State().WZ == 0x2701);
	CHECK(memptr.Steps(1) == 12);
	CHECK(memptr.F() == (c_FlagH | c_FlagY));
	memptr.Steps(2);
	CHECK(memptr.F() == c_FlagH);

	Machine indexed{ 0xDD, 0xCB, 0x05, 0x46, 0xFD, 0xCB, 0xFB, 0x7E };	// BIT 0,(IX+5) / BIT 7,(IY-5)
	state = indexed.Edit();
	state.IX = 0x3000;
	state.IY = 0x0810;
	indexed.Cpu.SetState(state);
	indexed.Bus.Memory[0x080B] = 0x80;
	CHECK(indexed.Steps(1) == 20);
	CHECK(indexed.F() == (c_FlagZ | c_FlagPV | c_FlagH | c_FlagY));
	CHECK(indexed.Steps(1) == 20);
	CHECK(indexed.F() == (c_FlagS | c_FlagH | c_FlagX));
}

TEST_CASE("SET and RES change one bit in a register or in memory without touching the flags")
{
	Machine machine{ 0xCB, 0xC7, 0xCB, 0xBF, 0xCB, 0xDE, 0xCB, 0x86, 0xDD, 0xCB, 0x02, 0xFE };	// SET 0,A / RES 7,A / SET 3,(HL) / RES 0,(HL) / SET 7,(IX+2)
	Z80State state = machine.Edit();
	state.AF = 0x80FF;
	state.HL = 0x8000;
	state.IX = 0x8000;
	machine.Cpu.SetState(state);
	machine.Bus.Memory[0x8000] = 0x01;

	CHECK(machine.Steps(2) == 16);
	CHECK(machine.A() == 0x01);
	CHECK(machine.Steps(2) == 30);
	CHECK(machine.Bus.Memory[0x8000] == 0x08);
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8002] == 0x80);
	CHECK(machine.F() == 0xFF);
}

TEST_CASE("Undocumented DDCB forms also copy the result into a register")
{
	Machine machine{
		0xDD, 0xCB, 0x01, 0xC0,	// SET 0,(IX+1) -> B
		0xDD, 0xCB, 0x01, 0x05,	// RLC (IX+1) -> L
		0xFD, 0xCB, 0x00, 0x8C,	// RES 1,(IY+0) -> H
		0xDD, 0xCB, 0x01, 0x47,	// BIT 0,(IX+1): no register is written
	};
	Z80State state = machine.Edit();
	state.IX = 0x8000;
	state.IY = 0x8001;
	state.AF = 0x5500;
	machine.Cpu.SetState(state);
	machine.Bus.Memory[0x8001] = 0x80;

	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8001] == 0x81);
	CHECK(machine.State().BC == 0x8100);
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8001] == 0x03);
	// The copy goes to the real L, not IXL.
	CHECK(machine.State().HL == 0x0003);
	CHECK(machine.State().IX == 0x8000);
	CHECK(machine.Steps(1) == 23);
	CHECK(machine.Bus.Memory[0x8001] == 0x01);
	CHECK(machine.State().HL == 0x0103);
	CHECK(machine.Steps(1) == 20);
	CHECK(machine.A() == 0x55);
}

TEST_CASE("DD and FD prefixes expose the halves of IX and IY as registers")
{
	Machine machine{
		0xDD, 0x26, 0x12,	// LD IXH,12h
		0xDD, 0x2E, 0x34,	// LD IXL,34h
		0xDD, 0x7C,			// LD A,IXH
		0xFD, 0x67,			// LD IYH,A
		0xFD, 0x6D,			// LD IYL,IYL
		0xDD, 0x45,			// LD B,IXL
		0xDD, 0x2C,			// INC IXL
		0xFD, 0x25,			// DEC IYH
		0xDD, 0x65,			// LD IXH,IXL
	};
	Z80State state = machine.Edit();
	state.HL = 0xAAAA;
	machine.Cpu.SetState(state);
	CHECK(machine.Steps(2) == 22);
	CHECK(machine.State().IX == 0x1234);
	CHECK(machine.Steps(7) == 56);
	CHECK(machine.A() == 0x12);
	CHECK(machine.State().IY == 0x1100);
	CHECK(machine.State().BC == 0x3400);
	CHECK(machine.State().IX == 0x3535);
	CHECK(machine.State().HL == 0xAAAA);
}

TEST_CASE("Indexed loads use the real H and L and leave the index register alone")
{
	Machine machine{
		0xDD, 0x66, 0x05,		// LD H,(IX+5)
		0xDD, 0x6E, 0x06,		// LD L,(IX+6)
		0xFD, 0x74, 0x00,		// LD (IY+0),H
		0xFD, 0x75, 0x01,		// LD (IY+1),L
		0xDD, 0x36, 0xFF, 0x99,	// LD (IX-1),99h
		0xDD, 0xEB,				// EX DE,HL: not affected by the prefix
	};
	Z80State state = machine.Edit();
	state.IX = 0x8000;
	state.IY = 0x9000;
	machine.Cpu.SetState(state);
	machine.Bus.Load(0x8005, { 0x12, 0x34 });

	CHECK(machine.Steps(4) == 4 * 19);
	CHECK(machine.State().HL == 0x1234);
	CHECK(machine.State().IX == 0x8000);
	CHECK(machine.Bus.Memory[0x9000] == 0x12);
	CHECK(machine.Bus.Memory[0x9001] == 0x34);
	CHECK(machine.Steps(1) == 19);
	CHECK(machine.Bus.Memory[0x7FFF] == 0x99);
	CHECK(machine.Steps(1) == 8);
	CHECK(machine.State().DE == 0x1234);
	CHECK(machine.State().HL == 0x0000);
	CHECK(machine.State().IX == 0x8000);
}

TEST_CASE("IX and IY replace HL in 16-bit loads, arithmetic, stack operations and JP")
{
	Machine machine{
		0xDD, 0x21, 0x00, 0x10,	// LD IX,1000h
		0xFD, 0x21, 0x00, 0x20,	// LD IY,2000h
		0xDD, 0x29,				// ADD IX,IX
		0xFD, 0x09,				// ADD IY,BC
		0xDD, 0xE5,				// PUSH IX
		0xFD, 0xE1,				// POP IY
		0xDD, 0x22, 0x00, 0x80,	// LD (8000h),IX
		0xFD, 0x2A, 0x00, 0x80,	// LD IY,(8000h)
		0xDD, 0xF9,				// LD SP,IX
		0xFD, 0xE9,				// JP (IY)
	};
	Z80State state = machine.Edit();
	state.BC = 0x0234;
	state.HL = 0x5555;
	machine.Cpu.SetState(state);

	CHECK(machine.Steps(2) == 28);
	CHECK(machine.Steps(2) == 30);
	CHECK(machine.State().IX == 0x2000);
	CHECK(machine.State().IY == 0x2234);
	CHECK(machine.Steps(2) == 15 + 14);
	CHECK(machine.State().IY == 0x2000);
	CHECK(machine.Steps(2) == 40);
	CHECK(machine.Bus.Memory[0x8001] == 0x20);
	CHECK(machine.Steps(2) == 10 + 8);
	CHECK(machine.State().SP == 0x2000);
	CHECK(machine.State().PC == 0x2000);
	CHECK(machine.State().HL == 0x5555);
}

TEST_CASE("Every instruction form takes its documented number of T-states")
{
	struct Case
	{
		std::array<uint8_t, 4> Code;
		int32_t Cycles;
	};
	const Case cases[] = {
		{ { 0x00 }, 4 }, { { 0x01, 0x34, 0x12 }, 10 }, { { 0x02 }, 7 }, { { 0x03 }, 6 }, { { 0x04 }, 4 },
		{ { 0x06, 0x12 }, 7 }, { { 0x07 }, 4 }, { { 0x08 }, 4 }, { { 0x09 }, 11 }, { { 0x0A }, 7 },
		{ { 0x0B }, 6 }, { { 0x22, 0x00, 0x80 }, 16 }, { { 0x2A, 0x00, 0x80 }, 16 }, { { 0x27 }, 4 },
		{ { 0x2F }, 4 }, { { 0x32, 0x00, 0x80 }, 13 }, { { 0x3A, 0x00, 0x80 }, 13 }, { { 0x34 }, 11 },
		{ { 0x35 }, 11 }, { { 0x36, 0x12 }, 10 }, { { 0x37 }, 4 }, { { 0x3F }, 4 }, { { 0x40 }, 4 },
		{ { 0x46 }, 7 }, { { 0x70 }, 7 }, { { 0x76 }, 4 }, { { 0x80 }, 4 }, { { 0x86 }, 7 },
		{ { 0xC6, 0x01 }, 7 }, { { 0xC1 }, 10 }, { { 0xC5 }, 11 }, { { 0xC3, 0x00, 0x80 }, 10 },
		{ { 0xC9 }, 10 }, { { 0xCD, 0x00, 0x80 }, 17 }, { { 0xC7 }, 11 }, { { 0xD3, 0x01 }, 11 },
		{ { 0xDB, 0x01 }, 11 }, { { 0xD9 }, 4 }, { { 0xE3 }, 19 }, { { 0xE9 }, 4 }, { { 0xEB }, 4 },
		{ { 0xF3 }, 4 }, { { 0xF9 }, 6 }, { { 0xFB }, 4 }, { { 0xF5 }, 11 }, { { 0xF1 }, 10 },

		{ { 0xCB, 0x00 }, 8 }, { { 0xCB, 0x06 }, 15 }, { { 0xCB, 0x40 }, 8 }, { { 0xCB, 0x46 }, 12 },
		{ { 0xCB, 0x80 }, 8 }, { { 0xCB, 0x86 }, 15 }, { { 0xCB, 0xC0 }, 8 }, { { 0xCB, 0xC6 }, 15 },

		{ { 0xED, 0x40 }, 12 }, { { 0xED, 0x41 }, 12 }, { { 0xED, 0x42 }, 15 }, { { 0xED, 0x4A }, 15 },
		{ { 0xED, 0x43, 0x00, 0x80 }, 20 }, { { 0xED, 0x4B, 0x00, 0x80 }, 20 }, { { 0xED, 0x44 }, 8 },
		{ { 0xED, 0x45 }, 14 }, { { 0xED, 0x4D }, 14 }, { { 0xED, 0x46 }, 8 }, { { 0xED, 0x56 }, 8 },
		{ { 0xED, 0x5E }, 8 }, { { 0xED, 0x47 }, 9 }, { { 0xED, 0x4F }, 9 }, { { 0xED, 0x57 }, 9 },
		{ { 0xED, 0x5F }, 9 }, { { 0xED, 0x67 }, 18 }, { { 0xED, 0x6F }, 18 }, { { 0xED, 0x70 }, 12 },
		{ { 0xED, 0x71 }, 12 }, { { 0xED, 0xA0 }, 16 }, { { 0xED, 0xA1 }, 16 }, { { 0xED, 0xA2 }, 16 },
		{ { 0xED, 0xA3 }, 16 }, { { 0xED, 0xA8 }, 16 }, { { 0xED, 0xA9 }, 16 }, { { 0xED, 0xAA }, 16 },
		{ { 0xED, 0xAB }, 16 },

		{ { 0xDD, 0x21, 0x34, 0x12 }, 14 }, { { 0xDD, 0x22, 0x00, 0x80 }, 20 }, { { 0xDD, 0x2A, 0x00, 0x80 }, 20 },
		{ { 0xDD, 0x23 }, 10 }, { { 0xDD, 0x2B }, 10 }, { { 0xDD, 0x09 }, 15 }, { { 0xDD, 0x34, 0x01 }, 23 },
		{ { 0xDD, 0x35, 0x01 }, 23 }, { { 0xDD, 0x36, 0x01, 0x12 }, 19 }, { { 0xDD, 0x46, 0x01 }, 19 },
		{ { 0xDD, 0x70, 0x01 }, 19 }, { { 0xDD, 0x86, 0x01 }, 19 }, { { 0xDD, 0xBE, 0x01 }, 19 },
		{ { 0xDD, 0xE1 }, 14 }, { { 0xDD, 0xE5 }, 15 }, { { 0xDD, 0xE3 }, 23 }, { { 0xDD, 0xE9 }, 8 },
		{ { 0xDD, 0xF9 }, 10 }, { { 0xDD, 0x24 }, 8 }, { { 0xDD, 0x26, 0x12 }, 11 }, { { 0xDD, 0x44 }, 8 },
		{ { 0xDD, 0x84 }, 8 }, { { 0xDD, 0x00 }, 8 }, { { 0xDD, 0x41 }, 8 },
		{ { 0xFD, 0x21, 0x34, 0x12 }, 14 }, { { 0xFD, 0x34, 0x01 }, 23 }, { { 0xFD, 0x7E, 0x01 }, 19 },
		{ { 0xFD, 0xE3 }, 23 }, { { 0xFD, 0x19 }, 15 },

		{ { 0xDD, 0xCB, 0x01, 0x06 }, 23 }, { { 0xDD, 0xCB, 0x01, 0x46 }, 20 }, { { 0xDD, 0xCB, 0x01, 0x86 }, 23 },
		{ { 0xDD, 0xCB, 0x01, 0xC6 }, 23 }, { { 0xDD, 0xCB, 0x01, 0x00 }, 23 }, { { 0xDD, 0xCB, 0x01, 0x47 }, 20 },
		{ { 0xFD, 0xCB, 0x01, 0x3E }, 23 }, { { 0xFD, 0xCB, 0x01, 0x7E }, 20 }, { { 0xFD, 0xCB, 0x01, 0xFE }, 23 },
	};
	for (const Case& test : cases)
	{
		CAPTURE(test.Code[0]);
		CAPTURE(test.Code[1]);
		CAPTURE(test.Code[3]);
		Machine machine;
		for (size_t i = 0; i < test.Code.size(); i++)
			machine.Bus.Memory[0x0100 + i] = test.Code[i];
		Z80State state;
		state.PC = 0x0100;
		state.SP = 0xF000;
		state.HL = 0x8000;
		state.IX = 0x8000;
		state.IY = 0x8000;
		state.BC = 0x0000;
		machine.Cpu.SetState(state);
		CHECK(machine.Cpu.Step() == test.Cycles);
	}
}

TEST_CASE("Unconditional jumps, calls and returns transfer control and maintain MEMPTR")
{
	Machine machine{ 0xC3, 0x00, 0x10 };	// JP 1000h
	machine.Bus.Load(0x1000, { 0xCD, 0x00, 0x20 });	// CALL 2000h
	machine.Bus.Load(0x2000, { 0xC9 });				// RET
	machine.Bus.Load(0x1003, { 0x18, 0xFB });		// JR 1000h
	machine.Bus.Load(0x1100, { 0xE9 });				// JP (HL)

	CHECK(machine.Steps(1) == 10);
	CHECK(machine.State().PC == 0x1000);
	CHECK(machine.State().WZ == 0x1000);
	CHECK(machine.Steps(1) == 17);
	CHECK(machine.State().PC == 0x2000);
	CHECK(machine.State().SP == 0xEFFE);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x03);
	CHECK(machine.Bus.Memory[0xEFFF] == 0x10);
	CHECK(machine.Steps(1) == 10);
	CHECK(machine.State().PC == 0x1003);
	CHECK(machine.State().SP == 0xF000);
	CHECK(machine.Steps(1) == 12);
	CHECK(machine.State().PC == 0x1000);
	CHECK(machine.State().WZ == 0x1000);

	Z80State state = machine.Edit();
	state.PC = 0x1100;
	state.HL = 0x4321;
	machine.Cpu.SetState(state);
	CHECK(machine.Steps(1) == 4);
	CHECK(machine.State().PC == 0x4321);
}

TEST_CASE("Conditional jumps, calls and returns test each flag and cost more when taken")
{
	// Condition codes in opcode order: NZ, Z, NC, C, PO, PE, P, M.
	constexpr uint8_t flagOf[8] = { c_FlagZ, c_FlagZ, c_FlagC, c_FlagC, c_FlagPV, c_FlagPV, c_FlagS, c_FlagS };
	for (uint8_t condition = 0; condition < 8; condition++)
	{
		for (int32_t flagSet = 0; flagSet < 2; flagSet++)
		{
			CAPTURE(condition);
			CAPTURE(flagSet);
			const uint8_t flags = flagSet ? flagOf[condition] : static_cast<uint8_t>(~flagOf[condition]);
			const bool taken = (flagSet != 0) == ((condition & 1) != 0);

			Machine jump{ static_cast<uint8_t>(0xC2 | (condition << 3)), 0x00, 0x10 };
			jump.SetAF(0, flags);
			CHECK(jump.Steps(1) == 10);
			CHECK(jump.State().PC == (taken ? 0x1000 : 0x0003));
			CHECK(jump.State().WZ == 0x1000);

			Machine call{ static_cast<uint8_t>(0xC4 | (condition << 3)), 0x00, 0x10 };
			call.SetAF(0, flags);
			CHECK(call.Steps(1) == (taken ? 17 : 10));
			CHECK(call.State().PC == (taken ? 0x1000 : 0x0003));
			CHECK(call.State().SP == (taken ? 0xEFFE : 0xF000));

			Machine ret{ static_cast<uint8_t>(0xC0 | (condition << 3)) };
			ret.Bus.Load(0xF000, { 0x34, 0x12 });
			ret.SetAF(0, flags);
			CHECK(ret.Steps(1) == (taken ? 11 : 5));
			CHECK(ret.State().PC == (taken ? 0x1234 : 0x0001));

			if (condition < 4)
			{
				Machine relative{ static_cast<uint8_t>(0x20 | (condition << 3)), 0x7F };
				relative.SetAF(0, flags);
				CHECK(relative.Steps(1) == (taken ? 12 : 7));
				CHECK(relative.State().PC == (taken ? 0x0081 : 0x0002));
			}
		}
	}
}

TEST_CASE("DJNZ decrements B and branches until it reaches zero")
{
	Machine machine{ 0x10, 0xFE };	// DJNZ to itself
	Z80State state = machine.Edit();
	state.BC = 0x0300;
	state.AF = 0x00FF;
	machine.Cpu.SetState(state);
	CHECK(machine.Steps(1) == 13);
	CHECK(machine.State().PC == 0x0000);
	CHECK(machine.Steps(1) == 13);
	CHECK(machine.Steps(1) == 8);
	CHECK(machine.State().PC == 0x0002);
	CHECK(machine.State().BC == 0x0000);
	CHECK(machine.F() == 0xFF);

	// B = 0 wraps to FFh and loops 256 times in total.
	Machine wrap{ 0x10, 0xFE };
	int32_t iterations = 0;
	do
	{
		wrap.Steps(1);
		iterations++;
	} while (wrap.State().PC == 0x0000 && iterations < 1000);
	CHECK(iterations == 256);
}

TEST_CASE("RST pushes the return address and jumps to its vector in 11 T-states")
{
	for (uint8_t vector = 0; vector < 8; vector++)
	{
		CAPTURE(vector);
		Machine machine;
		machine.Bus.Memory[0x1234] = static_cast<uint8_t>(0xC7 | (vector << 3));
		Z80State state;
		state.PC = 0x1234;
		state.SP = 0xF000;
		machine.Cpu.SetState(state);
		CHECK(machine.Steps(1) == 11);
		CHECK(machine.State().PC == vector * 8);
		CHECK(machine.State().WZ == vector * 8);
		CHECK(machine.Bus.Memory[0xEFFF] == 0x12);
		CHECK(machine.Bus.Memory[0xEFFE] == 0x35);
	}
}

TEST_CASE("IN A,(n) and OUT (n),A put A on the upper address lines and leave the flags alone")
{
	Machine machine{ 0xD3, 0x34, 0xDB, 0x56 };	// OUT (34h),A / IN A,(56h)
	machine.SetAF(0x12, 0xFF);
	machine.Bus.PortInput = 0x80;
	CHECK(machine.Steps(2) == 22);
	REQUIRE(machine.Bus.Ports.size() == 2);
	CHECK(machine.Bus.Ports[0] == RamBus::PortAccess{ true, 0x1234, 0x12 });
	CHECK(machine.Bus.Ports[1] == RamBus::PortAccess{ false, 0x1256, 0x80 });
	CHECK(machine.A() == 0x80);
	CHECK(machine.F() == 0xFF);
	CHECK(machine.State().WZ == 0x1257);
}

TEST_CASE("IN r,(C) sets flags from the value read; the undocumented ED 70 only sets flags and ED 71 outputs zero")
{
	Machine machine{ 0xED, 0x50, 0xED, 0x70, 0xED, 0x59, 0xED, 0x71 };	// IN D,(C) / IN (C) / OUT (C),E / OUT (C),0
	Z80State state = machine.Edit();
	state.AF = 0x00FF;
	state.Q = 0xFF;
	state.BC = 0x5678;
	state.DE = 0x00AB;
	machine.Cpu.SetState(state);

	machine.Bus.PortInput = 0x80;
	CHECK(machine.Steps(1) == 12);
	CHECK(machine.State().DE == 0x80AB);
	CHECK(machine.F() == (c_FlagS | c_FlagC));
	CHECK(machine.State().WZ == 0x5679);

	machine.Bus.PortInput = 0x00;
	machine.Steps(1);
	CHECK(machine.F() == (c_FlagZ | c_FlagPV | c_FlagC));
	CHECK(machine.State().BC == 0x5678);
	CHECK(machine.State().HL == 0x0000);

	CHECK(machine.Steps(2) == 24);
	REQUIRE(machine.Bus.Ports.size() == 4);
	CHECK(machine.Bus.Ports[0] == RamBus::PortAccess{ false, 0x5678, 0x80 });
	CHECK(machine.Bus.Ports[2] == RamBus::PortAccess{ true, 0x5678, 0xAB });
	CHECK(machine.Bus.Ports[3] == RamBus::PortAccess{ true, 0x5678, 0x00 });
}

TEST_CASE("LDI and LDD copy one byte and derive bits 3 and 5 from A plus the byte")
{
	Machine machine{ 0xED, 0xA0, 0xED, 0xA8 };	// LDI / LDD
	Z80State state = machine.Edit();
	state.AF = 0x00FF;
	state.Q = 0xFF;
	state.HL = 0x8000;
	state.DE = 0x9000;
	state.BC = 0x0002;
	machine.Cpu.SetState(state);
	machine.Bus.Load(0x8000, { 0x0A, 0x55 });

	CHECK(machine.Steps(1) == 16);
	CHECK(machine.Bus.Memory[0x9000] == 0x0A);
	CHECK(machine.State().HL == 0x8001);
	CHECK(machine.State().DE == 0x9001);
	CHECK(machine.State().BC == 0x0001);
	// A + byte = 0Ah: bit 3 -> X, bit 1 -> Y. BC != 0 -> P/V. S, Z and C survive; H and N clear.
	CHECK(machine.F() == (c_FlagS | c_FlagZ | c_FlagC | c_FlagPV | c_FlagY | c_FlagX));

	CHECK(machine.Steps(1) == 16);
	CHECK(machine.Bus.Memory[0x9001] == 0x55);
	CHECK(machine.State().HL == 0x8000);
	CHECK(machine.State().DE == 0x9000);
	CHECK(machine.State().BC == 0x0000);
	// 55h: bit 3 clear, bit 1 clear; BC == 0 clears P/V.
	CHECK(machine.F() == (c_FlagS | c_FlagZ | c_FlagC));
}

TEST_CASE("LDIR repeats in 21 T-state iterations with a 16 T-state final one")
{
	Machine machine;
	machine.Bus.Load(0x2800, { 0xED, 0xB0 });
	machine.Bus.Load(0x8000, { 0x11, 0x22, 0x33 });
	Z80State state;
	state.PC = 0x2800;
	state.AF = 0x0000;
	state.HL = 0x8000;
	state.DE = 0x9000;
	state.BC = 0x0003;
	machine.Cpu.SetState(state);

	CHECK(machine.Steps(1) == 21);
	CHECK(machine.State().PC == 0x2800);
	CHECK(machine.State().WZ == 0x2801);
	// While repeating, X/Y show bits 11 and 13 of the instruction's address (28h), not of A + byte.
	CHECK(machine.F() == (c_FlagPV | c_FlagY | c_FlagX));
	CHECK(machine.Steps(1) == 21);
	CHECK(machine.Steps(1) == 16);
	CHECK(machine.State().PC == 0x2802);
	CHECK(machine.State().BC == 0x0000);
	CHECK(machine.State().HL == 0x8003);
	CHECK(machine.State().DE == 0x9003);
	CHECK(machine.Bus.Memory[0x9000] == 0x11);
	CHECK(machine.Bus.Memory[0x9001] == 0x22);
	CHECK(machine.Bus.Memory[0x9002] == 0x33);
	// Final iteration: A + 33h = 33h -> bit 1 set -> Y; bit 3 clear.
	CHECK(machine.F() == c_FlagY);
}

TEST_CASE("LDDR copies downwards")
{
	Machine machine{ 0xED, 0xB8 };
	machine.Bus.Load(0x8000, { 0x11, 0x22, 0x33 });
	Z80State state = machine.Edit();
	state.HL = 0x8002;
	state.DE = 0x8003;
	state.BC = 0x0003;
	machine.Cpu.SetState(state);
	CHECK(machine.Steps(3) == 21 + 21 + 16);
	// An overlapping move towards higher addresses is safe in this direction.
	CHECK(machine.Bus.Memory[0x8001] == 0x11);
	CHECK(machine.Bus.Memory[0x8002] == 0x22);
	CHECK(machine.Bus.Memory[0x8003] == 0x33);
	CHECK(machine.State().HL == 0x7FFF);
}

TEST_CASE("CPI compares without storing and derives bits 3 and 5 from A - byte - H")
{
	Machine machine{ 0xED, 0xA1, 0xED, 0xA9 };	// CPI / CPD
	Z80State state = machine.Edit();
	state.AF = 0x1001;
	state.Q = 0x01;
	state.HL = 0x8000;
	state.BC = 0x0002;
	state.WZ = 0x1000;
	machine.Cpu.SetState(state);
	machine.Bus.Load(0x8000, { 0x01, 0x10 });

	CHECK(machine.Steps(1) == 16);
	CHECK(machine.A() == 0x10);
	CHECK(machine.State().HL == 0x8001);
	CHECK(machine.State().BC == 0x0001);
	CHECK(machine.State().WZ == 0x1001);
	// 10h - 01h = 0Fh with a half borrow; 0Fh - 1 = 0Eh: bit 3 -> X, bit 1 -> Y. Carry survives.
	CHECK(machine.F() == (c_FlagH | c_FlagPV | c_FlagN | c_FlagY | c_FlagX | c_FlagC));

	CHECK(machine.Steps(1) == 16);
	CHECK(machine.State().HL == 0x8000);
	CHECK(machine.State().BC == 0x0000);
	CHECK(machine.State().WZ == 0x1000);
	CHECK(machine.F() == (c_FlagZ | c_FlagN | c_FlagC));
}

TEST_CASE("CPIR stops at a match or when BC runs out")
{
	Machine found{ 0xED, 0xB1 };
	found.Bus.Load(0x8000, { 0x01, 0x02, 0x03, 0x04 });
	Z80State state = found.Edit();
	state.AF = 0x0300;
	state.HL = 0x8000;
	state.BC = 0x0004;
	found.Cpu.SetState(state);
	CHECK(found.Steps(3) == 21 + 21 + 16);
	CHECK(found.State().PC == 0x0002);
	CHECK(found.State().HL == 0x8003);
	CHECK(found.State().BC == 0x0001);
	CHECK((found.F() & (c_FlagZ | c_FlagPV)) == (c_FlagZ | c_FlagPV));

	Machine exhausted{ 0xED, 0xB9 };	// CPDR
	state = exhausted.Edit();
	state.AF = 0xEE00;
	state.HL = 0x8001;
	state.BC = 0x0002;
	exhausted.Cpu.SetState(state);
	CHECK(exhausted.Steps(2) == 21 + 16);
	CHECK(exhausted.State().PC == 0x0002);
	CHECK(exhausted.State().HL == 0x7FFF);
	CHECK((exhausted.F() & (c_FlagZ | c_FlagPV)) == 0);
}

TEST_CASE("INI reads a port into memory; MEMPTR and the port address use B before the decrement")
{
	Machine machine{ 0xED, 0xA2, 0xED, 0xAA };	// INI / IND
	Z80State state = machine.Edit();
	state.BC = 0x0210;
	state.HL = 0x8000;
	machine.Cpu.SetState(state);
	machine.Bus.PortInput = 0xFF;

	CHECK(machine.Steps(1) == 16);
	REQUIRE(machine.Bus.Ports.size() == 1);
	CHECK(machine.Bus.Ports[0] == RamBus::PortAccess{ false, 0x0210, 0xFF });
	CHECK(machine.Bus.Memory[0x8000] == 0xFF);
	CHECK(machine.State().HL == 0x8001);
	CHECK(machine.State().BC == 0x0110);
	CHECK(machine.State().WZ == 0x0211);
	// FFh + (C + 1) = 110h: carry -> H and C. Bit 7 of the data -> N. Parity of (10h & 7) ^ B = 1 is odd.
	CHECK(machine.F() == (c_FlagH | c_FlagN | c_FlagC));

	machine.Bus.PortInput = 0x00;
	CHECK(machine.Steps(1) == 16);
	CHECK(machine.Bus.Ports[1] == RamBus::PortAccess{ false, 0x0110, 0x00 });
	CHECK(machine.Bus.Memory[0x8001] == 0x00);
	CHECK(machine.State().HL == 0x8000);
	CHECK(machine.State().BC == 0x0010);
	CHECK(machine.State().WZ == 0x010F);
	// 00h + (C - 1) = 0Fh; parity of (0Fh & 7) ^ 0 = 7 is odd. B == 0 -> Z.
	CHECK(machine.F() == c_FlagZ);
}

TEST_CASE("OUTI writes memory to a port with B already decremented on the address lines")
{
	Machine machine{ 0xED, 0xA3, 0xED, 0xAB };	// OUTI / OUTD
	Z80State state = machine.Edit();
	state.BC = 0x0210;
	state.HL = 0x10FF;
	machine.Cpu.SetState(state);
	machine.Bus.Memory[0x10FF] = 0x80;
	machine.Bus.Memory[0x1100] = 0x01;

	CHECK(machine.Steps(1) == 16);
	REQUIRE(machine.Bus.Ports.size() == 1);
	CHECK(machine.Bus.Ports[0] == RamBus::PortAccess{ true, 0x0110, 0x80 });
	CHECK(machine.State().HL == 0x1100);
	CHECK(machine.State().WZ == 0x0111);
	// 80h + L (00h after the increment) = 80h: no carry. Bit 7 -> N. Parity of (80h & 7) ^ B = 1 is odd.
	CHECK(machine.F() == c_FlagN);

	CHECK(machine.Steps(1) == 16);
	CHECK(machine.Bus.Ports[1] == RamBus::PortAccess{ true, 0x0010, 0x01 });
	CHECK(machine.State().HL == 0x10FF);
	CHECK(machine.State().WZ == 0x000F);
	// 01h + L (FFh) = 100h: carry -> H and C. Parity of (00h & 7) ^ 0 is even. B == 0 -> Z.
	CHECK(machine.F() == (c_FlagZ | c_FlagH | c_FlagPV | c_FlagC));
}

TEST_CASE("INIR and OTIR repeat until B is zero")
{
	Machine input{ 0xED, 0xB2 };
	Z80State state = input.Edit();
	state.BC = 0x0340;
	state.HL = 0x8000;
	input.Cpu.SetState(state);
	input.Bus.PortInput = 0x5A;
	CHECK(input.Steps(3) == 21 + 21 + 16);
	CHECK(input.State().PC == 0x0002);
	CHECK(input.State().BC == 0x0040);
	CHECK(input.State().HL == 0x8003);
	REQUIRE(input.Bus.Ports.size() == 3);
	CHECK(input.Bus.Ports[0].Port == 0x0340);
	CHECK(input.Bus.Ports[2].Port == 0x0140);
	CHECK(input.Bus.Memory[0x8002] == 0x5A);
	CHECK((input.F() & c_FlagZ) != 0);

	Machine output{ 0xED, 0xBB };	// OTDR
	output.Bus.Load(0x8000, { 0x01, 0x02, 0x03 });
	state = output.Edit();
	state.BC = 0x0340;
	state.HL = 0x8002;
	output.Cpu.SetState(state);
	CHECK(output.Steps(3) == 21 + 21 + 16);
	REQUIRE(output.Bus.Ports.size() == 3);
	CHECK(output.Bus.Ports[0] == RamBus::PortAccess{ true, 0x0240, 0x03 });
	CHECK(output.Bus.Ports[1] == RamBus::PortAccess{ true, 0x0140, 0x02 });
	CHECK(output.Bus.Ports[2] == RamBus::PortAccess{ true, 0x0040, 0x01 });
	CHECK(output.State().HL == 0x7FFF);
}

TEST_CASE("A repeating INIR or OTIR leaks the PC adjustment into bits 3 and 5, H and P/V")
{
	// Same register values and data, once single-shot (INI) and once repeating (INIR at 2800h).
	const auto run = [](uint8_t opcode, uint8_t data)
	{
		Machine machine;
		machine.Bus.Load(0x2800, { 0xED, opcode });
		Z80State state;
		state.PC = 0x2800;
		state.AF = 0x0000;
		state.BC = 0x0310;
		state.HL = 0x8000;
		machine.Cpu.SetState(state);
		machine.Bus.PortInput = data;
		machine.Cpu.Step();
		return machine.F();
	};

	// Data 00h: 00h + 11h, no carry. INI: P/V from parity of (11h & 7) ^ 2 = 3 (even).
	CHECK(run(0xA2, 0x00) == c_FlagPV);
	// INIR: X/Y from the address (28h); without carry P/V is flipped when B & 7 = 2 has odd parity.
	CHECK(run(0xB2, 0x00) == (c_FlagY | c_FlagX));

	// Data FFh: FFh + 11h carries. INI: H, C, N; parity of (10h & 7) ^ 2 is odd.
	CHECK(run(0xA2, 0xFF) == (c_FlagH | c_FlagN | c_FlagC));
	// INIR with carry and bit 7 of the data set: H = (B & 0Fh) == 0 -> clear; P/V flipped when
	// (B - 1) & 7 = 1 has odd parity -> set.
	CHECK(run(0xB2, 0xFF) == (c_FlagN | c_FlagC | c_FlagPV | c_FlagY | c_FlagX));
}

TEST_CASE("R counts opcode fetches in its low seven bits and keeps bit 7")
{
	Machine machine{
		0x00,					// NOP: 1
		0xCB, 0x00,				// RLC B: 2
		0xED, 0x44,				// NEG: 2
		0xDD, 0x23,				// INC IX: 2
		0xDD, 0xCB, 0x00, 0x06,	// RLC (IX+0): 2, the displacement and final opcode are not M1 cycles
		0x3E, 0x12,				// LD A,12h: 1
	};
	machine.Steps(6);
	CHECK(machine.State().R == 10);

	Machine wrap{ 0x00, 0x00 };
	Z80State state = wrap.Edit();
	state.R = 0xFF;
	wrap.Cpu.SetState(state);
	wrap.Steps(1);
	CHECK(wrap.State().R == 0x80);
	wrap.Steps(1);
	CHECK(wrap.State().R == 0x81);
}

TEST_CASE("LD R,A writes all eight bits and LD A,R reads R after its own two fetches")
{
	Machine machine{ 0x3E, 0x90, 0xED, 0x4F, 0xED, 0x5F };	// LD A,90h / LD R,A / LD A,R
	machine.Steps(2);
	CHECK(machine.State().R == 0x90);
	CHECK(machine.Steps(1) == 9);
	CHECK(machine.A() == 0x92);
	CHECK(machine.F() == c_FlagS);
}

TEST_CASE("LD A,I copies IFF2 into P/V, and an interrupt accepted right after it clears P/V")
{
	Machine enabled{ 0xED, 0x57, 0x00 };	// LD A,I
	Z80State state = enabled.Edit();
	state.I = 0x28;
	state.AF = 0x00FF;
	state.IFF1 = true;
	state.IFF2 = true;
	state.InterruptMode = 1;
	enabled.Cpu.SetState(state);
	CHECK(enabled.Steps(1) == 9);
	CHECK(enabled.A() == 0x28);
	CHECK(enabled.F() == (c_FlagPV | c_FlagY | c_FlagX | c_FlagC));

	// NMOS quirk: with an interrupt taken straight afterwards, the stacked flags show P/V clear.
	enabled.Cpu.SetInterruptLine(true);
	enabled.Steps(1);
	CHECK(enabled.State().PC == 0x0038);
	CHECK(enabled.F() == (c_FlagY | c_FlagX | c_FlagC));

	Machine later{ 0xED, 0x57, 0x00 };
	later.Cpu.SetState(state);
	later.Steps(2);
	later.Cpu.SetInterruptLine(true);
	later.Steps(1);
	CHECK(later.State().PC == 0x0038);
	CHECK((later.F() & c_FlagPV) != 0);

	Machine disabled{ 0xED, 0x57 };
	state.I = 0x00;
	state.IFF1 = false;
	state.IFF2 = false;
	disabled.Cpu.SetState(state);
	disabled.Steps(1);
	CHECK(disabled.F() == (c_FlagZ | c_FlagC));
}

TEST_CASE("SCF and CCF take bits 3 and 5 from A alone only when the previous instruction changed the flags")
{
	// CP 28h with A = 0 leaves F = BBh (X and Y set from the operand) and Q == F.
	Machine afterFlags{ 0xFE, 0x28, 0x37 };	// CP 28h / SCF
	afterFlags.Steps(1);
	CHECK(afterFlags.F() == 0xBB);
	CHECK(afterFlags.Steps(1) == 4);
	CHECK(afterFlags.F() == (c_FlagS | c_FlagC));

	// With a NOP in between Q is zero and the old F bits are OR-ed in.
	Machine afterNop{ 0xFE, 0x28, 0x00, 0x37 };	// CP 28h / NOP / SCF
	afterNop.Steps(3);
	CHECK(afterNop.F() == (c_FlagS | c_FlagC | c_FlagY | c_FlagX));

	// POP AF loads F without it counting as a flag-changing instruction.
	Machine afterPop{ 0xF1, 0x3F };	// POP AF / CCF
	afterPop.Bus.Load(0xF000, { 0x28 | c_FlagC, 0x00 });
	afterPop.Steps(2);
	CHECK(afterPop.F() == (c_FlagH | c_FlagY | c_FlagX));

	// A always contributes.
	Machine fromA{ 0x37 };
	fromA.SetAF(0x28, 0x00);
	fromA.Steps(1);
	CHECK(fromA.F() == (c_FlagC | c_FlagY | c_FlagX));

	// CCF moves the old carry into H.
	Machine complement{ 0x3F, 0x3F };
	complement.SetAF(0x00, c_FlagC | c_FlagN | c_FlagZ);
	complement.Steps(1);
	CHECK(complement.F() == (c_FlagZ | c_FlagH));
	complement.Steps(1);
	CHECK(complement.F() == (c_FlagZ | c_FlagC));
}

TEST_CASE("Undefined ED opcodes are two-byte no-operations")
{
	for (uint8_t opcode : { 0x00, 0x3F, 0x77, 0x7F, 0x80, 0xA4, 0xBF, 0xC0, 0xFF })
	{
		CAPTURE(opcode);
		Machine machine{ 0xED, opcode };
		Z80State before = machine.Edit();
		CHECK(machine.Steps(1) == 8);
		before.PC = 0x0002;
		before.R = 2;
		CHECK(machine.State() == before);
	}
}

TEST_CASE("A DD or FD prefix in front of another prefix is a 4 T-state step that holds off interrupts")
{
	Machine machine{ 0xDD, 0xFD, 0xDD, 0x21, 0x34, 0x12, 0x00 };	// DD FD / LD IX,1234h / NOP
	Z80State state = machine.Edit();
	state.IFF1 = true;
	state.IFF2 = true;
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);

	CHECK(machine.Steps(1) == 4);
	CHECK(machine.State().PC == 0x0001);
	CHECK(machine.State().PrefixPending);
	// Both kinds of interrupt now arrive in the middle of the chain.
	machine.Cpu.SetInterruptLine(true);
	machine.Cpu.TriggerNMI();
	CHECK(machine.Steps(1) == 4);
	CHECK(machine.State().PC == 0x0002);
	// Only the last prefix counts.
	CHECK(machine.Steps(1) == 14);
	CHECK(machine.State().IX == 0x1234);
	CHECK(machine.State().IY == 0x0000);
	CHECK(machine.State().R == 4);
	CHECK(machine.State().SP == 0xF000);
	// With the chain complete, the latched NMI goes first.
	CHECK(machine.Steps(1) == 11);
	CHECK(machine.State().PC == 0x0066);
}

TEST_CASE("A DD prefix in front of ED is ignored")
{
	Machine machine{ 0xDD, 0xED, 0x44 };	// DD / NEG
	machine.SetAF(0x01, 0x00);
	CHECK(machine.Steps(2) == 12);
	CHECK(machine.A() == 0xFF);
	CHECK(machine.State().PC == 0x0003);
}

TEST_CASE("HALT idles in 4 T-state steps with PC past the instruction until an interrupt arrives")
{
	Machine machine{ 0x76, 0x3C };	// HALT / INC A
	machine.Bus.Load(0x0038, { 0xC9 });	// RET
	Z80State state = machine.Edit();
	state.IFF1 = true;
	state.IFF2 = true;
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);

	CHECK(machine.Steps(1) == 4);
	CHECK(machine.State().Halted);
	CHECK(machine.State().PC == 0x0001);
	CHECK(machine.Steps(3) == 12);
	CHECK(machine.State().PC == 0x0001);
	CHECK(machine.State().R == 4);
	CHECK(machine.A() == 0x00);

	machine.Cpu.SetInterruptLine(true);
	CHECK(machine.Steps(1) == 13);
	CHECK_FALSE(machine.State().Halted);
	CHECK(machine.State().PC == 0x0038);
	machine.Cpu.SetInterruptLine(false);
	// The handler returns to the instruction after HALT.
	machine.Steps(2);
	CHECK(machine.A() == 0x01);
	CHECK(machine.State().PC == 0x0002);
}

TEST_CASE("A halted CPU with interrupts disabled ignores INT but still wakes on NMI")
{
	Machine machine{ 0x76 };
	machine.Cpu.SetInterruptLine(true);
	machine.Steps(5);
	CHECK(machine.State().Halted);
	CHECK(machine.State().PC == 0x0001);

	machine.Cpu.TriggerNMI();
	CHECK(machine.Steps(1) == 11);
	CHECK_FALSE(machine.State().Halted);
	CHECK(machine.State().PC == 0x0066);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x01);
}

TEST_CASE("Run consumes at least the requested T-states, also while halted")
{
	Machine machine{ 0x00, 0x00, 0x21, 0x34, 0x12, 0x76 };	// NOP / NOP / LD HL,1234h / HALT
	CHECK(machine.Cpu.Run(1) == 4);
	CHECK(machine.Cpu.Run(5) == 14);
	CHECK(machine.State().PC == 0x0005);
	CHECK(machine.Cpu.Run(0) == 0);
	CHECK(machine.Cpu.Run(-5) == 0);

	const uint8_t refreshBefore = machine.State().R;
	// HALT itself, then idle NOPs: 4 + 24 * 4 = 100.
	CHECK(machine.Cpu.Run(100) == 100);
	CHECK(machine.State().Halted);
	CHECK(machine.Cpu.Run(101) == 104);
	CHECK(machine.State().R == static_cast<uint8_t>((refreshBefore + 1 + 24 + 26) & 0x7F));
	CHECK(machine.Cpu.GetTotalCycles() == 4 + 14 + 100 + 104);

	// Stepping and running through a halt account identically.
	Machine stepped{ 0x76 };
	Machine ran{ 0x76 };
	stepped.Steps(50);
	ran.Cpu.Run(200);
	CHECK(stepped.State() == ran.State());
	CHECK(stepped.Cpu.GetTotalCycles() == ran.Cpu.GetTotalCycles());
}

TEST_CASE("Run wakes a halted CPU when an interrupt is pending")
{
	Machine machine{ 0xFB, 0x76 };	// EI / HALT
	machine.Bus.Load(0x0038, { 0x3C, 0x76 });	// INC A / HALT
	Z80State state = machine.Edit();
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);
	machine.Cpu.Run(40);
	CHECK(machine.State().Halted);
	CHECK(machine.A() == 0x00);

	machine.Cpu.SetInterruptLine(true);
	// 13 (interrupt entry) + 4 (INC A) + 4 (HALT), then idle; IFF1 is now clear so INT is ignored.
	CHECK(machine.Cpu.Run(40) == 41);
	CHECK(machine.A() == 0x01);
	CHECK(machine.State().Halted);
	CHECK(machine.State().PC == 0x003A);
}

TEST_CASE("EI enables interrupts only after the following instruction")
{
	Machine machine{ 0xFB, 0x3C, 0x3C };	// EI / INC A / INC A
	Z80State state = machine.Edit();
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);
	machine.Cpu.SetInterruptLine(true);

	CHECK(machine.Steps(1) == 4);
	CHECK(machine.State().IFF1);
	CHECK(machine.State().IFF2);
	CHECK(machine.State().EIPending);
	// The instruction after EI always runs.
	CHECK(machine.Steps(1) == 4);
	CHECK(machine.A() == 0x01);
	CHECK(machine.State().PC == 0x0002);
	// Now the interrupt is taken, before the second INC.
	CHECK(machine.Steps(1) == 13);
	CHECK(machine.State().PC == 0x0038);
	CHECK(machine.A() == 0x01);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x02);
	CHECK_FALSE(machine.State().IFF1);
	CHECK_FALSE(machine.State().IFF2);
}

TEST_CASE("EI followed by DI never lets an interrupt in, and a run of EIs defers it to the end")
{
	Machine guarded{ 0xFB, 0xF3, 0x00, 0x00 };	// EI / DI / NOP / NOP
	guarded.Cpu.SetInterruptLine(true);
	guarded.Steps(4);
	CHECK(guarded.State().PC == 0x0004);
	CHECK(guarded.Bus.Memory[0xEFFE] == 0x00);

	Machine chained{ 0xFB, 0xFB, 0xFB, 0x00, 0x00 };	// EI / EI / EI / NOP / NOP
	Z80State state = chained.Edit();
	state.InterruptMode = 1;
	chained.Cpu.SetState(state);
	chained.Cpu.SetInterruptLine(true);
	chained.Steps(4);
	CHECK(chained.State().PC == 0x0004);
	chained.Steps(1);
	CHECK(chained.State().PC == 0x0038);
}

TEST_CASE("The interrupt line is level sensitive: a request withdrawn before it is accepted is lost")
{
	Machine machine{ 0xF3, 0xFB, 0x00, 0x00 };	// DI / EI / NOP / NOP
	Z80State state = machine.Edit();
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);
	machine.Cpu.SetInterruptLine(true);
	machine.Steps(1);
	machine.Cpu.SetInterruptLine(false);
	machine.Steps(3);
	CHECK(machine.State().PC == 0x0004);
	CHECK(machine.State().SP == 0xF000);
}

TEST_CASE("Interrupt mode 0 executes the instruction the device puts on the bus")
{
	Machine machine{ 0xFB, 0x00, 0x00 };	// EI / NOP / NOP (IM 0 after reset)
	machine.Bus.InterruptData = 0xEF;	// RST 28h
	machine.Steps(2);
	machine.Cpu.SetInterruptLine(true);
	CHECK(machine.Steps(1) == 13);
	CHECK(machine.Bus.Acknowledges == 1);
	CHECK(machine.State().PC == 0x0028);
	CHECK(machine.State().SP == 0xEFFE);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x02);
	CHECK(machine.Bus.Memory[0xEFFF] == 0x00);
	CHECK_FALSE(machine.State().IFF1);
	CHECK(machine.State().R == 3);

	// A floating bus reads FFh: RST 38h.
	Machine floating{ 0xFB, 0x00, 0x00 };
	floating.Steps(2);
	floating.Cpu.SetInterruptLine(true);
	CHECK(floating.Steps(1) == 13);
	CHECK(floating.State().PC == 0x0038);
}

TEST_CASE("Interrupt mode 1 calls 0038h in 13 T-states without reading the bus")
{
	Machine machine{ 0xED, 0x56, 0xFB, 0x00, 0x00 };	// IM 1 / EI / NOP / NOP
	machine.Bus.InterruptData = 0x00;
	machine.Steps(3);
	CHECK(machine.State().InterruptMode == 1);
	machine.Cpu.SetInterruptLine(true);
	CHECK(machine.Steps(1) == 13);
	CHECK(machine.State().PC == 0x0038);
	CHECK(machine.State().WZ == 0x0038);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x04);
	CHECK(machine.Bus.Acknowledges == 0);
}

TEST_CASE("Interrupt mode 2 fetches the handler address from the table at I:vector in 19 T-states")
{
	Machine machine{ 0x3E, 0x40, 0xED, 0x47, 0xED, 0x5E, 0xFB, 0x00, 0x00 };	// LD A,40h / LD I,A / IM 2 / EI / NOP / NOP
	machine.Bus.Load(0x4010, { 0x34, 0x12 });
	machine.Bus.InterruptData = 0x10;
	machine.Steps(5);
	CHECK(machine.State().InterruptMode == 2);
	CHECK(machine.State().I == 0x40);
	machine.Cpu.SetInterruptLine(true);
	CHECK(machine.Steps(1) == 19);
	CHECK(machine.Bus.Acknowledges == 1);
	CHECK(machine.State().PC == 0x1234);
	CHECK(machine.State().WZ == 0x1234);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x08);
	CHECK_FALSE(machine.State().IFF1);
	CHECK_FALSE(machine.State().IFF2);
}

TEST_CASE("IM selects the mode through all of its documented and mirrored encodings")
{
	constexpr uint8_t opcodes[8] = { 0x46, 0x4E, 0x56, 0x5E, 0x66, 0x6E, 0x76, 0x7E };
	constexpr uint8_t modes[8] = { 0, 0, 1, 2, 0, 0, 1, 2 };
	for (size_t i = 0; i < 8; i++)
	{
		CAPTURE(opcodes[i]);
		Machine machine{ 0xED, opcodes[i] };
		Z80State state = machine.Edit();
		state.InterruptMode = static_cast<uint8_t>(modes[i] == 0 ? 2 : 0);
		machine.Cpu.SetState(state);
		CHECK(machine.Steps(1) == 8);
		CHECK(machine.State().InterruptMode == modes[i]);
	}
}

TEST_CASE("NMI takes 11 T-states, jumps to 0066h and keeps IFF2 so RETN can restore IFF1")
{
	Machine machine{ 0xFB, 0x00, 0x00, 0x00 };	// EI / NOP / NOP / NOP
	machine.Bus.Load(0x0066, { 0xED, 0x45 });	// RETN
	machine.Steps(2);
	machine.Cpu.TriggerNMI();
	CHECK(machine.State().NMIPending);

	CHECK(machine.Steps(1) == 11);
	CHECK_FALSE(machine.State().NMIPending);
	CHECK(machine.State().PC == 0x0066);
	CHECK(machine.State().WZ == 0x0066);
	CHECK_FALSE(machine.State().IFF1);
	CHECK(machine.State().IFF2);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x02);
	CHECK(machine.State().R == 3);

	// A maskable request is ignored inside the handler.
	machine.Cpu.SetInterruptLine(true);
	CHECK(machine.Steps(1) == 14);
	CHECK(machine.State().PC == 0x0002);
	CHECK(machine.State().IFF1);
	machine.Cpu.SetInterruptLine(false);

	// The edge was consumed: no second NMI.
	machine.Steps(1);
	CHECK(machine.State().PC == 0x0003);
}

TEST_CASE("NMI has priority over INT and is accepted with interrupts disabled")
{
	Machine machine{ 0x00, 0x00 };
	Z80State state = machine.Edit();
	state.IFF1 = true;
	state.IFF2 = true;
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);
	machine.Cpu.SetInterruptLine(true);
	machine.Cpu.TriggerNMI();
	machine.Steps(1);
	CHECK(machine.State().PC == 0x0066);

	Machine disabled{ 0xF3, 0x00 };
	disabled.Steps(1);
	disabled.Cpu.TriggerNMI();
	disabled.Steps(1);
	CHECK(disabled.State().PC == 0x0066);
	CHECK_FALSE(disabled.State().IFF2);
}

TEST_CASE("RETI and RETN both copy IFF2 into IFF1 and take 14 T-states")
{
	for (uint8_t opcode : { 0x45, 0x4D, 0x55, 0x5D, 0x65, 0x6D, 0x75, 0x7D })
	{
		CAPTURE(opcode);
		Machine machine{ 0xED, opcode };
		machine.Bus.Load(0xF000, { 0x34, 0x12 });
		Z80State state = machine.Edit();
		state.IFF2 = true;
		machine.Cpu.SetState(state);
		CHECK(machine.Steps(1) == 14);
		CHECK(machine.State().PC == 0x1234);
		CHECK(machine.State().WZ == 0x1234);
		CHECK(machine.State().SP == 0xF002);
		CHECK(machine.State().IFF1);
	}
}

TEST_CASE("An interrupt during LDIR stacks the instruction's own address so the copy resumes")
{
	Machine machine;
	machine.Bus.Load(0x0038, { 0xFB, 0xED, 0x4D });	// EI / RETI
	machine.Bus.Load(0x0100, { 0xED, 0xB0, 0x76 });	// LDIR / HALT
	machine.Bus.Load(0x8000, { 1, 2, 3, 4, 5, 6, 7, 8 });
	Z80State state;
	state.PC = 0x0100;
	state.SP = 0xF000;
	state.HL = 0x8000;
	state.DE = 0x9000;
	state.BC = 0x0008;
	state.IFF1 = true;
	state.IFF2 = true;
	state.InterruptMode = 1;
	machine.Cpu.SetState(state);

	machine.Steps(3);
	machine.Cpu.SetInterruptLine(true);
	CHECK(machine.Steps(1) == 13);
	machine.Cpu.SetInterruptLine(false);
	CHECK(machine.Bus.Memory[0xEFFE] == 0x00);
	CHECK(machine.Bus.Memory[0xEFFF] == 0x01);
	CHECK(machine.State().BC == 0x0005);

	CHECK(machine.RunUntilHalt() > 0);
	CHECK(machine.State().BC == 0x0000);
	for (uint16_t i = 0; i < 8; i++)
		CHECK(machine.Bus.Memory[0x9000 + i] == i + 1);
}

TEST_CASE("Several Z80 instances run independently and state can be saved and restored")
{
	Machine first{ 0x3E, 0x11, 0x3C, 0x3C, 0x3C };	// LD A,11h / INC A x3
	Machine second{ 0x3E, 0x80, 0x3D, 0x3D, 0x3D };	// LD A,80h / DEC A x3
	first.Steps(2);
	second.Steps(3);
	first.Steps(1);
	CHECK(first.A() == 0x13);
	CHECK(second.A() == 0x7E);
	CHECK(first.Cpu.GetTotalCycles() == 15);
	CHECK(second.Cpu.GetTotalCycles() == 15);

	// Rewind the first CPU to a snapshot and replay: same result.
	const Z80State snapshot = first.State();
	first.Steps(1);
	const Z80State after = first.State();
	first.Cpu.SetState(snapshot);
	CHECK(first.State() == snapshot);
	first.Steps(1);
	CHECK(first.State() == after);

	// A state copied to another CPU continues identically there.
	second.Bus.Memory = first.Bus.Memory;
	second.Cpu.SetState(snapshot);
	second.Steps(1);
	CHECK(second.State() == after);
}

// --- Small programs ----------------------------------------------------------------------------

TEST_CASE("Program: a DJNZ loop sums 1 to 10")
{
	Machine machine{
		0x06, 0x0A,			//       ld b,10
		0xAF,				//       xor a
		0x80,				// loop: add a,b
		0x10, 0xFD,			//       djnz loop
		0x32, 0x00, 0x80,	//       ld ($8000),a
		0x76,				//       halt
	};
	// 7 + 4 + 10 * 4 + 9 * 13 + 8 + 13 + 4
	CHECK(machine.RunUntilHalt() == 193);
	CHECK(machine.Bus.Memory[0x8000] == 55);
	CHECK(machine.State().PC == 0x000A);
}

TEST_CASE("Program: a shift-and-add multiply subroutine is called twice")
{
	Machine machine{
		0x31, 0x00, 0xF0,	//       ld sp,$f000
		0x26, 0x0D,			//       ld h,13
		0x1E, 0x11,			//       ld e,17
		0xCD, 0x18, 0x00,	//       call mul
		0x22, 0x00, 0x80,	//       ld ($8000),hl
		0x26, 0xFF,			//       ld h,255
		0x1E, 0xFF,			//       ld e,255
		0xCD, 0x18, 0x00,	//       call mul
		0x22, 0x02, 0x80,	//       ld ($8002),hl
		0x76,				//       halt
		0xC5,				// mul:  push bc          ; hl = h * e
		0x16, 0x00,			//       ld d,0
		0x6A,				//       ld l,d
		0x06, 0x08,			//       ld b,8
		0x29,				// mul1: add hl,hl
		0x30, 0x01,			//       jr nc,mul2
		0x19,				//       add hl,de
		0x10, 0xFA,			// mul2: djnz mul1
		0xC1,				//       pop bc
		0xC9,				//       ret
	};
	Z80State state = machine.Edit();
	state.BC = 0xBEEF;
	machine.Cpu.SetState(state);

	CHECK(machine.RunUntilHalt() > 0);
	CHECK(machine.Bus.Memory[0x8000] == 0xDD);	// 13 * 17 = 221
	CHECK(machine.Bus.Memory[0x8001] == 0x00);
	CHECK(machine.Bus.Memory[0x8002] == 0x01);	// 255 * 255 = FE01h
	CHECK(machine.Bus.Memory[0x8003] == 0xFE);
	CHECK(machine.State().BC == 0xBEEF);
	CHECK(machine.State().SP == 0xF000);
}

TEST_CASE("Program: LDIR copies a string and CPIR finds its terminator")
{
	Machine machine{
		0x21, 0x1B, 0x00,		//      ld hl,src
		0x11, 0x00, 0x80,		//      ld de,$8000
		0x01, 0x06, 0x00,		//      ld bc,6
		0xED, 0xB0,				//      ldir
		0x21, 0x00, 0x80,		//      ld hl,$8000
		0xAF,					//      xor a
		0x47,					//      ld b,a
		0x4F,					//      ld c,a
		0xED, 0xB1,				//      cpir
		0xED, 0x43, 0x10, 0x80,	//      ld ($8010),bc
		0x22, 0x12, 0x80,		//      ld ($8012),hl
		0x76,					//      halt
		'H', 'E', 'L', 'L', 'O', 0x00,	// src: db "HELLO",0
	};
	CHECK(machine.RunUntilHalt() > 0);
	CHECK(std::string(reinterpret_cast<const char*>(&machine.Bus.Memory[0x8000])) == "HELLO");
	// BC counted down from 0 once per byte examined: -6.
	CHECK(machine.Bus.Memory[0x8010] == 0xFA);
	CHECK(machine.Bus.Memory[0x8011] == 0xFF);
	// HL points one past the terminator.
	CHECK(machine.Bus.Memory[0x8012] == 0x06);
	CHECK(machine.Bus.Memory[0x8013] == 0x80);
}

TEST_CASE("Program: an IM 1 handler counts three interrupts while the main loop waits in HALT")
{
	Machine machine{ 0xC3, 0x44, 0x00 };	//        jp start
	machine.Bus.Load(0x0038, {
		0xF5,				//        push af          ; interrupt handler
		0x3A, 0x00, 0x80,	//        ld a,($8000)
		0x3C,				//        inc a
		0x32, 0x00, 0x80,	//        ld ($8000),a
		0xF1,				//        pop af
		0xFB,				//        ei
		0xED, 0x4D,			//        reti
		0x31, 0x00, 0xF0,	// start: ld sp,$f000
		0xED, 0x56,			//        im 1
		0xFB,				//        ei
		0x76,				// main:  halt
		0x3A, 0x00, 0x80,	//        ld a,($8000)
		0xFE, 0x03,			//        cp 3
		0x20, 0xF8,			//        jr nz,main
		0xF3,				//        di
		0x76,				//        halt
	});

	// The "device" raises INT whenever the CPU is waiting with interrupts enabled and drops it
	// on acknowledge (IFF1 clear).
	int32_t interrupts = 0;
	bool finished = false;
	for (int32_t step = 0; step < 1000 && !finished; step++)
	{
		machine.Cpu.Step();
		const Z80State& state = machine.State();
		if (state.Halted && state.IFF1 && !machine.Cpu.GetInterruptLine())
		{
			machine.Cpu.SetInterruptLine(true);
			interrupts++;
		}
		else if (!state.IFF1)
		{
			machine.Cpu.SetInterruptLine(false);
		}
		finished = state.Halted && !state.IFF1;
	}

	CHECK(finished);
	CHECK(interrupts == 3);
	CHECK(machine.Bus.Memory[0x8000] == 3);
	CHECK(machine.State().PC == 0x0054);
	CHECK(machine.State().SP == 0xF000);
}

TEST_CASE("Program: an IM 2 handler reached through the vector table counts to five")
{
	Machine machine{
		0x31, 0x00, 0xF0,		//          ld sp,$f000
		0x3E, 0x40,				//          ld a,$40
		0xED, 0x47,				//          ld i,a
		0xED, 0x5E,				//          im 2
		0xDD, 0x21, 0x00, 0x80,	//          ld ix,$8000
		0xFB,					//          ei
		0x76,					// wait:    halt
		0x18, 0xFD,				//          jr wait
		0x08,					// handler: ex af,af'
		0xDD, 0x34, 0x00,		//          inc (ix+0)
		0xDD, 0x7E, 0x00,		//          ld a,(ix+0)
		0xFE, 0x05,				//          cp 5
		0x28, 0x04,				//          jr z,done
		0x08,					//          ex af,af'
		0xFB,					//          ei
		0xED, 0x4D,				//          reti
		0x76,					// done:    halt
	};
	machine.Bus.Load(0x4010, { 0x11, 0x00 });	// vector table entry -> handler
	machine.Bus.InterruptData = 0x10;

	int32_t interrupts = 0;
	bool finished = false;
	for (int32_t step = 0; step < 1000 && !finished; step++)
	{
		machine.Cpu.Step();
		const Z80State& state = machine.State();
		if (state.Halted && state.IFF1 && !machine.Cpu.GetInterruptLine())
		{
			machine.Cpu.SetInterruptLine(true);
			interrupts++;
		}
		else if (!state.IFF1)
		{
			machine.Cpu.SetInterruptLine(false);
		}
		finished = state.Halted && !state.IFF1;
	}

	CHECK(finished);
	CHECK(interrupts == 5);
	CHECK(machine.Bus.Acknowledges == 5);
	CHECK(machine.Bus.Memory[0x8000] == 5);
	CHECK(machine.State().PC == 0x0021);
	// The fifth handler never returned: its return address is still stacked.
	CHECK(machine.State().SP == 0xEFFE);
}
