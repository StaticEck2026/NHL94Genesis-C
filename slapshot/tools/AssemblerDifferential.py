#!/usr/bin/env python3
"""Differential test driver for the built-in 68000 and Z80 assemblers.

Generates instruction x addressing mode x size combinations, assembles every line with Slapshot's
assembler and with an independent one (GNU as for the 68000, z80asm for the Z80), and compares the
bytes and whether the line is accepted at all.

The oracles are development-time tools only: the unit tests never run them. With --write-data the
lines both assemblers agree on are frozen into Slapshot-Tests/data/Assembler/*.txt, which
AssemblerVectorTests.cpp replays.

    python3 tools/AssemblerDifferential.py --work /path/to/scratch [--cpu 68k|z80|all] [--write-data]

Every instruction is assembled as the unit

    BACK:
            <instruction>
            nop
    FWD:

so that it can refer to a label behind it (BACK) and one ahead of it (FWD).

Where the oracle legitimately produces different bytes the difference is classified here rather than
copied into the assembler (the target dialect is asm68k / SNASM68K / vasm, not GNU as):

  quick      GNU as turns add/sub #1-8 into ADDQ/SUBQ and move.l #-128..127,Dn into MOVEQ by default.
             Slapshot does this only with OptimizeAddQuick / OptimizeSubQuick / OptimizeMoveQuick, and
             the comparison is made with those options on.
  zero-disp  GNU as turns 0(An) into (An). Slapshot does it only with OptimizeZeroDisplacement; compared
             with the option on.
  relax      GNU as relaxes unsized branches in both directions and turns jmp/jsr to a label into a
             branch or a PC-relative jump. Slapshot shortens unsized branches to earlier labels only and
             never rewrites jmp/jsr.
  reloc      GNU as lists a relocatable label used as an absolute address as 0, and a DBcc to a constant
             address as a relocation, so the bytes cannot be compared.
  byte-imm   the unused high byte of a byte-sized immediate word: GNU as sign-extends the value into it
             (move.b #-1,d0 = 103C FFFF), Slapshot writes 00 (103C 00FF) as asm68k and vasm do. The CPU
             ignores that byte.
  gas-only   forms GNU as accepts that are not 68000 Motorola syntax or not MC68000 instructions, and
             Slapshot rejects (listed in the report).
  ours-only  forms Slapshot accepts and GNU as does not (listed in the report).

z80asm 1.8 is a weaker oracle than GNU as: it accepts many meaningless operand combinations (class
oracle-only, for example "and b,a" or "ret a") and it has three encoding defects, which are classified
as z80asm-defect-* (see classify_z80asm_defect).
"""

import argparse
import itertools
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCES = ROOT / "Slapshot" / "src"
DATA = ROOT / "Slapshot-Tests" / "data" / "Assembler"

DRIVER = r"""
// Assembles one instruction per input line as its own unit and prints "OK <hex>" or "ERR <message>".
// Input line: <options>\t<instruction>; options are letters (Q quick forms, Z zero displacement) or "-".
#include "Slapshot/MegaDrive/Assembler/M68000Assembler.h"
#include "Slapshot/MegaDrive/Assembler/Z80Assembler.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
using namespace Slapshot::MegaDrive;
int main(int argc, char** argv)
{
	if (argc != 3)
		return 2;
	bool z80 = std::string(argv[1]) == "z80";
	std::ifstream input(argv[2]);
	std::string line;
	while (std::getline(input, line))
	{
		size_t tab = line.find('\t');
		std::string flags = line.substr(0, tab);
		std::string instruction = line.substr(tab + 1);
		AssemblerOptions options;
		options.OptimizeAddQuick = options.OptimizeSubQuick = options.OptimizeMoveQuick = flags.find('Q') != std::string::npos;
		options.OptimizeZeroDisplacement = flags.find('Z') != std::string::npos;
		std::string unit = "BACK:\n\t" + instruction + "\n\tnop\nFWD:\n";
		AssemblyResult result = z80 ? Z80Assembler().AssembleSource(unit, "unit", options) : M68000Assembler().AssembleSource(unit, "unit", options);
		size_t nop = z80 ? 1 : 2;
		if (!result.Success || result.Binary.size() < nop)
		{
			std::string message = "no output";
			for (const AssemblerDiagnostic& diagnostic : result.Diagnostics)
			{
				if (diagnostic.Severity == DiagnosticSeverity::Error)
				{
					message = diagnostic.Message;
					break;
				}
			}
			std::printf("ERR %s\n", message.c_str());
			continue;
		}
		std::printf("OK ");
		for (size_t index = 0; index + nop < result.Binary.size(); index++)
			std::printf("%02X", result.Binary[index]);
		std::printf("\n");
	}
	return 0;
}
"""


def run(command, **arguments):
    return subprocess.run(command, capture_output=True, text=True, **arguments)


def build_driver(work):
    source = work / "DifferentialDriver.cpp"
    binary = work / "DifferentialDriver"
    source.write_text(DRIVER)
    files = sorted(str(p) for p in (SOURCES / "Slapshot" / "MegaDrive" / "Assembler").glob("*.cpp"))
    command = ["g++", "-std=c++20", "-O1", "-I", str(SOURCES), str(source), *files, str(SOURCES / "Slapshot" / "Core" / "Log.cpp"), "-o", str(binary)]
    result = run(command)
    if result.returncode != 0:
        sys.exit("driver build failed:\n" + result.stderr)
    return binary


def assemble_ours(driver, cpu, work, lines, flags="-"):
    """Returns one (accepted, hex-or-message) per line."""
    listing = work / f"ours_{cpu}.txt"
    listing.write_text("".join(f"{flags}\t{line}\n" for line in lines))
    result = run([str(driver), cpu, str(listing)])
    output = result.stdout.splitlines()
    if len(output) != len(lines):
        sys.exit(f"driver produced {len(output)} results for {len(lines)} lines\n{result.stderr[-2000:]}")
    return [(text.startswith("OK"), text[3:] if text.startswith("OK") else text[4:]) for text in output]


# --------------------------------------------------------------------------------------------------
# 68000
# --------------------------------------------------------------------------------------------------

M68K_OPERANDS = [
    "d0", "d7", "a0", "a7", "sp", "(a1)", "(a2)+", "-(a3)", "4(a4)", "(-2,a5)", "2(a0,d1.w)", "(-3,a6,a2.l)",
    "(1000).w", "(100000).l", "1000", "100000", "BACK(pc)", "(FWD,pc)", "BACK(pc,d2.w)", "(FWD,pc,a3.l)", "#100", "#-1", "#3",
    "sr", "ccr", "usp", "d0-d3/a0/a6",
]
M68K_SIZES = ["", ".b", ".w", ".l"]
M68K_TWO_OPERAND = [
    "move", "movea", "add", "adda", "addi", "addq", "addx", "sub", "suba", "subi", "subq", "subx", "and", "andi",
    "or", "ori", "eor", "eori", "cmp", "cmpa", "cmpi", "cmpm", "abcd", "sbcd", "mulu", "muls", "divu", "divs",
    "chk", "lea", "exg", "movem", "movep", "moveq", "btst", "bchg", "bclr", "bset", "asl", "asr", "lsl", "lsr",
    "rol", "ror", "roxl", "roxr", "link", "dbra", "dbeq",
]
M68K_ONE_OPERAND = [
    "clr", "neg", "negx", "not", "tst", "nbcd", "tas", "st", "sf", "shi", "sls", "scc", "scs", "sne", "seq", "svc",
    "svs", "spl", "smi", "sge", "slt", "sgt", "sle", "shs", "slo", "jmp", "jsr", "pea", "ext", "swap", "unlk",
    "asl", "asr", "lsl", "lsr", "rol", "ror", "roxl", "roxr", "trap", "stop",
]
M68K_NO_OPERAND = ["nop", "rts", "rte", "rtr", "reset", "trapv", "illegal"]
M68K_CONDITIONS = ["ra", "sr", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le", "hs", "lo"]
M68K_DBCC = ["t", "f", "ra", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le", "hs", "lo"]


def generate_68k():
    lines = []
    for mnemonic in M68K_TWO_OPERAND:
        for size in M68K_SIZES:
            for source, destination in itertools.product(M68K_OPERANDS, repeat=2):
                lines.append(f"{mnemonic}{size} {source},{destination}")
    for mnemonic in M68K_ONE_OPERAND:
        for size in M68K_SIZES:
            for operand in M68K_OPERANDS:
                lines.append(f"{mnemonic}{size} {operand}")
    for mnemonic in M68K_NO_OPERAND:
        lines.append(mnemonic)

    # Branches: every condition, every size, both directions.
    for condition in M68K_CONDITIONS:
        for size in ["", ".s", ".b", ".w"]:
            for target in ["BACK", "FWD"]:
                lines.append(f"b{condition}{size} {target}")
    for condition in M68K_DBCC:
        for register in ["d0", "d5"]:
            for target in ["BACK", "FWD"]:
                lines.append(f"db{condition} {register},{target}")

    # Value ranges and register coverage.
    registers = [f"d{n}" for n in range(8)] + [f"a{n}" for n in range(8)]
    for first, second in itertools.product(registers, repeat=2):
        lines.append(f"exg {first},{second}")
        lines.append(f"move.l {first},{second}")
        lines.append(f"move.w ({first if first[0] == 'a' else 'a0'},{second}.w),d0")
        lines.append(f"move.w 5({first if first[0] == 'a' else 'a1'},{second}.l),d1")
    for value in [-129, -128, -1, 0, 1, 127, 128, 255, 256]:
        lines.append(f"moveq #{value},d3")
        lines.append(f"move.b #{value},d1")
        lines.append(f"move.b #{value},(a0)")
        lines.append(f"cmpi.b #{value},d1")
        lines.append(f"move.w {value}(a0,d1.w),d2")
        lines.append(f"ori #{value},ccr")
    for value in [-32769, -32768, -1, 0, 1, 32767, 32768, 65535, 65536]:
        lines.append(f"move.w #{value},d1")
        lines.append(f"addi.w #{value},(a1)")
        lines.append(f"move.w {value}(a0),d2")
        lines.append(f"move.w ({value}).w,d2")
        lines.append(f"move.w {value},d2")
        lines.append(f"link a6,#{value}")
        lines.append(f"andi #{value},sr")
        lines.append(f"stop #{value}")
        lines.append(f"lea {value}(a3),a4")
    for value in [-2147483649, -2147483648, -1, 0, 2147483647, 4294967295, 4294967296]:
        lines.append(f"move.l #{value},d1")
        lines.append(f"cmpi.l #{value},(a2)")
        lines.append(f"move.l ({value}).l,d2")
    for value in range(0, 10):
        for mnemonic in ["addq", "subq", "add", "sub"]:
            for size in [".b", ".w", ".l"]:
                for destination in ["d1", "(a2)", "a3", "4(a4)"]:
                    lines.append(f"{mnemonic}{size} #{value},{destination}")
        for mnemonic in ["asl", "asr", "lsl", "lsr", "rol", "ror", "roxl", "roxr"]:
            for size in [".b", ".w", ".l"]:
                lines.append(f"{mnemonic}{size} #{value},d{value % 8}")
                lines.append(f"{mnemonic}{size} d{value % 8},d{(value + 3) % 8}")
    for value in [-129, -128, -1, 0, 1, 8, 127, 128]:
        for size in [".l", ""]:
            lines.append(f"move{size} #{value},d2")
    for value in [0, 1, 7, 8, 15, 16, 31, 32]:
        for mnemonic in ["btst", "bchg", "bclr", "bset"]:
            lines.append(f"{mnemonic} #{value},d1")
            lines.append(f"{mnemonic} #{value},(a1)")
        lines.append(f"trap #{value}")
    for displacement in [0, 1, -1]:
        for mnemonic in ["move.w", "lea", "pea", "tst.b"]:
            if mnemonic == "move.w":
                lines.append(f"move.w {displacement}(a1),{displacement}(a2)")
                lines.append(f"move.w ({displacement},a1),d0")
            elif mnemonic == "lea":
                lines.append(f"lea {displacement}(a1),a2")
            else:
                lines.append(f"{mnemonic} {displacement}(a1)")
    masks = ["d0", "a0", "d0-d7", "a0-a7", "d0-d7/a0-a7", "d1/d3/d5/a2/a4", "d0-a7", "d3-d1", "a6/d2", "d0/d0", "sp", "d7-a0"]
    for mask in masks:
        for size in [".w", ".l"]:
            for memory in ["-(sp)", "(a0)", "8(a1)", "(1000).w", "(sp)+", "BACK(pc)"]:
                lines.append(f"movem{size} {mask},{memory}")
                lines.append(f"movem{size} {memory},{mask}")
    return lines


LISTING = re.compile(r"^\s*(\d+)\s+(?:[0-9A-F?]{4}\s+)?((?:[0-9A-F]{4}\s)*[0-9A-F]{2,4})?\s")


def assemble_gas(work, lines):
    """Returns (accepted, hex) per line using one GNU as run and its listing."""
    source = work / "gas.s"
    listing = work / "gas.lst"
    with open(source, "w") as stream:
        for index, line in enumerate(lines):
            text = re.sub(r"\b(BACK|FWD)\b", lambda match: f"{match.group(1)}{index}", line)
            stream.write(f"BACK{index}:\n\t{text}\n\tnop\nFWD{index}:\n")
    result = run(["m68k-linux-gnu-as", "-m68000", "--register-prefix-optional", "--bitwise-or", f"-aln={listing}", "-o", str(work / "gas.o"), str(source)])
    rejected = set()
    for message in result.stderr.splitlines():
        match = re.match(r"^[^:]+:(\d+): (Error|Warning)", message)
        # A warning (value truncated, for example) means GNU as changed what was written: not a clean accept.
        if match:
            rejected.add(int(match.group(1)))
    bytes_by_line = {}
    for text in open(listing, errors="replace"):
        match = re.match(r"^\s*(\d+)\s+(.*)$", text)
        if not match:
            continue
        number = int(match.group(1))
        fields = match.group(2).split("\t")[0].split()
        # First field of the first listing row of a statement is the address (???? or hex).
        if number not in bytes_by_line:
            bytes_by_line[number] = ""
            fields = fields[1:]
        bytes_by_line[number] += "".join(field for field in fields if re.fullmatch(r"[0-9A-F]{2,4}", field))
    results = []
    for index in range(len(lines)):
        number = index * 4 + 2
        data = bytes_by_line.get(number, "")
        accepted = number not in rejected and data != ""
        results.append((accepted, data))
    return results


def byte_immediate_padding(gas_hex, ours_hex):
    """True when the two encodings differ only in the unused high byte of a byte-sized immediate word
    (GNU as sign-extends it to FF, Slapshot writes 00 as asm68k and vasm do)."""
    if len(gas_hex) != len(ours_hex) or len(gas_hex) < 8:
        return False
    return gas_hex[:4] == ours_hex[:4] and gas_hex[4:6] == "FF" and ours_hex[4:6] == "00" and gas_hex[6:] == ours_hex[6:]


def classify_68k(line, gas, ours, ours_quick, ours_zero):
    """Returns the class of a difference, or None when it is unexplained."""
    mnemonic = line.split()[0].split(".")[0]
    operands = line.split(None, 1)[1] if " " in line else ""
    gas_ok, gas_hex = gas
    ours_ok, ours_hex = ours
    if gas_ok and not ours_ok and mnemonic[:2] == "db" and not re.search(r",(BACK|FWD)$", operands):
        return "reloc"
    if gas_ok and ours_ok:
        if ours_quick[0] and ours_quick[1] == gas_hex:
            return "quick"
        if ours_zero[0] and ours_zero[1] == gas_hex:
            return "zero-disp"
        if byte_immediate_padding(gas_hex, ours_hex):
            return "byte-imm"
        if mnemonic[:2] == "db" and not re.search(r",(BACK|FWD)$", operands):
            return "reloc"
        if mnemonic in ("jmp", "jsr") or (mnemonic[0] == "b" and "." not in line.split()[0] and mnemonic not in ("btst", "bchg", "bclr", "bset")):
            return "relax"
        if re.search(r"(^|[ ,(#])(BACK|FWD)($|[ ,)])", operands) and not re.search(r"(BACK|FWD)\(pc|(BACK|FWD),pc", operands):
            return "reloc"
        return None
    return "gas-only" if gas_ok else "ours-only"


def differential_68k(driver, work, write_data):
    lines = generate_68k()
    gas = assemble_gas(work, lines)
    ours = assemble_ours(driver, "68k", work, lines)
    ours_quick = assemble_ours(driver, "68k", work, lines, "Q")
    ours_zero = assemble_ours(driver, "68k", work, lines, "Z")

    counts = {}
    examples = {}
    frozen = []
    for index, line in enumerate(lines):
        if gas[index][0] and ours[index][0] and gas[index][1] == ours[index][1]:
            kind = "match"
            frozen.append(("-", ours[index][1], line))
        elif not gas[index][0] and not ours[index][0]:
            kind = "both-reject"
            frozen.append(("-", "!", line))
        else:
            kind = classify_68k(line, gas[index], ours[index], ours_quick[index], ours_zero[index]) or "UNEXPLAINED"
            if kind == "quick":
                frozen.append(("Q", gas[index][1], line))
            elif kind == "zero-disp":
                frozen.append(("Z", gas[index][1], line))
        counts[kind] = counts.get(kind, 0) + 1
        examples.setdefault(kind, []).append(f"{line:40s} gas={gas[index][1] if gas[index][0] else 'rejected':24s} ours={ours[index][1]}")

    report(work, "68k", "GNU as", len(lines), counts, examples)
    if write_data:
        write_frozen(DATA / "M68000Encodings.txt", "GNU as 2.42 (m68k-linux-gnu-as -m68000 --register-prefix-optional --bitwise-or)", frozen, 2)
    return counts.get("UNEXPLAINED", 0)


# --------------------------------------------------------------------------------------------------
# Z80
# --------------------------------------------------------------------------------------------------

Z80_OPERANDS = [
    "a", "b", "c", "d", "e", "h", "l", "ixh", "ixl", "iyh", "iyl", "(hl)", "(ix+5)", "(iy-3)", "(ix)", "(bc)", "(de)", "(sp)",
    "(4660)", "(c)", "bc", "de", "hl", "sp", "af", "ix", "iy", "af'", "i", "r", "5", "200", "4660",
]
Z80_CONDITIONS = ["nz", "z", "nc", "c", "po", "pe", "p", "m"]


def generate_z80():
    lines = []
    for mnemonic in ["ld", "add", "adc", "sub", "sbc", "and", "xor", "or", "cp", "ex", "in", "out"]:
        for first, second in itertools.product(Z80_OPERANDS, repeat=2):
            lines.append(f"{mnemonic} {first},{second}")
    for mnemonic in ["add", "adc", "sub", "sbc", "and", "xor", "or", "cp", "inc", "dec", "push", "pop", "rlc", "rrc", "rl", "rr", "sla", "sra",
                     "sll", "srl", "jp", "call", "rst", "im", "in", "out", "ret", "djnz", "jr"]:
        for operand in Z80_OPERANDS:
            lines.append(f"{mnemonic} {operand}")
    for mnemonic in ["bit", "res", "set"]:
        for bit in range(0, 9):
            for operand in Z80_OPERANDS:
                lines.append(f"{mnemonic} {bit},{operand}")
    for mnemonic in ["nop", "halt", "di", "ei", "rlca", "rrca", "rla", "rra", "daa", "cpl", "scf", "ccf", "exx", "neg", "retn", "reti", "rrd", "rld",
                     "ldi", "cpi", "ini", "outi", "ldd", "cpd", "ind", "outd", "ldir", "cpir", "inir", "otir", "lddr", "cpdr", "indr", "otdr", "ret"]:
        lines.append(mnemonic)
    for condition in Z80_CONDITIONS:
        lines.append(f"ret {condition}")
        for target in ["BACK", "FWD", "4660"]:
            lines.append(f"jp {condition},{target}")
            lines.append(f"call {condition},{target}")
            lines.append(f"jr {condition},{target}")
    for target in ["BACK", "FWD"]:
        lines += [f"jp {target}", f"call {target}", f"jr {target}", f"djnz {target}"]
    for value in [0, 1, 2, 3, 7, 8, 16, 24, 32, 40, 48, 56, 64]:
        lines.append(f"rst {value}")
        lines.append(f"im {value}")
    for value in [-129, -128, -1, 0, 127, 128, 255, 256]:
        lines += [f"ld a,{value}", f"ld (ix+{value}),b" if value >= 0 else f"ld (ix{value}),b", f"add a,{value}", f"ld (hl),{value}", f"in a,({value})"]
    for value in [-32769, -32768, -1, 0, 32767, 65535, 65536]:
        lines += [f"ld hl,{value}", f"ld ({value}),a", f"jp {value}", f"ld sp,({value})"]
    return lines


def assemble_z80asm(work, lines):
    results = []
    source = work / "z80unit.asm"
    binary = work / "z80unit.bin"
    for line in lines:
        source.write_text(f"BACK:\n\t{line}\n\tnop\nFWD:\n")
        if binary.exists():
            binary.unlink()
        result = run(["z80asm", "-o", str(binary), str(source)])
        data = binary.read_bytes() if binary.exists() else b""
        # A warning means z80asm changed or doubted what was written: not a clean accept.
        accepted = result.returncode == 0 and len(data) >= 1 and "arning" not in result.stderr
        results.append((accepted, data[:-1].hex().upper() if accepted else result.stderr.strip().splitlines()[-1] if result.stderr.strip() else "rejected"))
    return results


def classify_z80asm_defect(line, oracle_hex, ours_hex):
    """z80asm 1.8 assembles three families wrongly. They are recognised here by the exact shape of its
    wrong output (the Zilog tables give ADD A,H = 84, so ADD A,IXH = DD 84); the right encodings are covered by hand-written tests against the Zilog opcode tables."""
    mnemonic, operands = line.split(None, 1)
    # IXH/IYH and IXL/IYL are swapped when used as an arithmetic operand (opcode off by one).
    if re.search(r"i[xy][hl]", operands) and len(oracle_hex) == 4 and len(ours_hex) == 4 and oracle_hex[:2] == ours_hex[:2] \
            and abs(int(oracle_hex[2:], 16) - int(ours_hex[2:], 16)) == 1:
        return "z80asm-defect-ixh"
    # "adc a" and "sbc a" with one operand come out as the IXL forms (DD 8D / DD 9D) instead of 8F / 9F.
    if line in ("adc a", "sbc a") and oracle_hex in ("DD8D", "DD9D") and ours_hex in ("8F", "9F"):
        return "z80asm-defect-ixh"
    # "and a,r" (and xor, or, cp) drops the second operand and operates on A.
    if mnemonic in ("and", "xor", "or", "cp") and operands.startswith("a,") and oracle_hex in ("A7", "AF", "B7", "BF"):
        return "z80asm-defect-a,r"
    # (ix) / (iy) without a displacement: the displacement byte is missing.
    if re.search(r"\(i[xy]\)", operands):
        for position in range(2, len(ours_hex) - 1, 2):
            if ours_hex[position:position + 2] == "00" and ours_hex[:position] + ours_hex[position + 2:] == oracle_hex:
                return "z80asm-defect-(ix)"
    return None


def differential_z80(driver, work, write_data):
    lines = generate_z80()
    oracle = assemble_z80asm(work, lines)
    ours = assemble_ours(driver, "z80", work, lines)
    counts = {}
    examples = {}
    frozen = []
    for index, line in enumerate(lines):
        if oracle[index][0] and ours[index][0] and oracle[index][1] == ours[index][1]:
            kind = "match"
            frozen.append(("-", ours[index][1], line))
        elif not oracle[index][0] and not ours[index][0]:
            kind = "both-reject"
            frozen.append(("-", "!", line))
        elif oracle[index][0] and ours[index][0]:
            kind = classify_z80asm_defect(line, oracle[index][1], ours[index][1]) or "DIFFERENT-BYTES"
        else:
            kind = "oracle-only" if oracle[index][0] else "ours-only"
        counts[kind] = counts.get(kind, 0) + 1
        examples.setdefault(kind, []).append(f"{line:28s} z80asm={oracle[index][1] if oracle[index][0] else 'rejected':14s} ours={ours[index][1]}")
    report(work, "z80", "z80asm", len(lines), counts, examples)
    if write_data:
        write_frozen(DATA / "Z80Encodings.txt", "z80asm 1.8", frozen, 1)
    return counts.get("DIFFERENT-BYTES", 0)


# --------------------------------------------------------------------------------------------------

def report(work, cpu, oracle, total, counts, examples):
    path = work / f"differential_{cpu}.txt"
    with open(path, "w") as stream:
        stream.write(f"{cpu}: {total} lines compared with {oracle}\n")
        for kind in sorted(counts):
            stream.write(f"  {kind:16s} {counts[kind]}\n")
        for kind in sorted(examples):
            if kind in ("match", "both-reject"):
                continue
            stream.write(f"\n== {kind} ({counts[kind]}) ==\n")
            for example in examples[kind]:
                stream.write(example + "\n")
    print(f"{cpu}: {total} lines compared with {oracle}")
    for kind in sorted(counts):
        print(f"  {kind:16s} {counts[kind]}")
    print(f"  full report: {path}")


def write_frozen(path, oracle, records, keep_every):
    """Writes '<options>\\t<hex or !>\\t<instruction>' records. Accepted encodings are thinned to every
    keep_every-th record (the full set is hundreds of thousands of lines); rejected lines to a tenth of that."""
    path.parent.mkdir(parents=True, exist_ok=True)
    kept = []
    accepted = 0
    rejected = 0
    for options, data, line in records:
        if data == "!":
            rejected += 1
            if rejected % (keep_every * 10) != 0:
                continue
        else:
            accepted += 1
            if options == "-" and accepted % keep_every != 0:
                continue
        kept.append(f"{options}\t{data}\t{line}\n")
    with open(path, "w") as stream:
        stream.write(f"# Generated by tools/AssemblerDifferential.py --write-data. Do not edit.\n")
        stream.write(f"# Every record was produced identically by Slapshot's assembler and by {oracle}.\n")
        stream.write("# Format: options <tab> expected bytes in hex, or ! when the line must be rejected <tab> instruction.\n")
        stream.write("# Options: - none, Q quick-form optimisations on, Z zero-displacement optimisation on.\n")
        stream.write("# The instruction is assembled as: BACK: / <instruction> / nop / FWD:  (the nop is not part of the bytes).\n")
        stream.writelines(kept)
    print(f"  wrote {len(kept)} records to {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work", required=True, help="scratch directory for the driver build and temporary files")
    parser.add_argument("--cpu", choices=["68k", "z80", "all"], default="all")
    parser.add_argument("--write-data", action="store_true", help="refresh the frozen vectors under Slapshot-Tests/data/Assembler")
    arguments = parser.parse_args()

    work = pathlib.Path(arguments.work)
    work.mkdir(parents=True, exist_ok=True)
    driver = build_driver(work)
    unexplained = 0
    if arguments.cpu in ("68k", "all"):
        unexplained += differential_68k(driver, work, arguments.write_data)
    if arguments.cpu in ("z80", "all"):
        unexplained += differential_z80(driver, work, arguments.write_data)
    if unexplained:
        print(f"{unexplained} unexplained differences")
    return 1 if unexplained else 0


if __name__ == "__main__":
    sys.exit(main())
