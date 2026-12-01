#!/usr/bin/env python3
"""Generates the differential test vectors for the Slapshot MC68000 core.

Every vector is one instruction executed from a pseudo-random machine state. The expected
outcome comes from an independent implementation: QEMU's m68k CPU, driven through the Python
`unicorn` package (tested with 2.1.4). A second independent source, GNU objdump for the plain
68000, supplies the instruction length of all 65536 opcodes (and thereby which are illegal).

Outputs (under Slapshot-Tests/data/M68000/):
    Vectors.bin        single-instruction vectors, replayed by M68000Tests.cpp
    OpcodeLengths.bin  65536 bytes: length in bytes of the instruction starting with that
                       opcode word according to objdump, 0 when it is not a 68000 instruction

The run is deterministic (fixed seeds, no clock): the same tool versions give the same files.

    python3 tools/GenerateM68000Vectors.py [--per-form N] [--out DIR] [--no-objdump]

File format of Vectors.bin (all integers big-endian):
    char[8]  "SSM68KV1"
    u32      vector count
    u16      group count, then per group: u8 name length, name, u32 vector count
    vectors, stored group after group:
        u8   flags            bit 0: start in supervisor mode
                              bits 1-5: CCR bits (C V Z N X) the test must not compare
        u32  seed             expands to the initial registers, CCR, interrupt mask and PC
        u8   word count, then that many u16 instruction words placed at PC
        u32  final PC
        u16  final SR
        u32  register mask    bit n: register n changed (0-7 D, 8-15 A, 16 the inactive SP)
        u32  per set bit      new value
        u8   write count, then per byte written: u24 address, u8 final value

Initial memory is not stored: byte at address a is MemoryPattern(a), overlaid by the instruction
words followed by four $60FE words (see TRAILER_WORDS). The seed expansion and the pattern are
implemented identically in M68000Tests.cpp.

What is NOT covered by the vectors, and why (each is covered by hand-written tests instead):
  * Anything that raises an exception (TRAP, TRAPV with V set, CHK out of range, division by
    zero, illegal / line-A / line-F opcodes, privilege violations, address errors). Unicorn
    stops with UC_ERR_EXCEPTION instead of building a 68000 stack frame; those attempts are
    discarded and another seed is tried.
  * RTE, RTR and TRAPV: unicorn's QEMU raises an exception for all three on its 68000 model
    (TRAPV even with V clear).
  * STOP is included, but the vectors only see SR and PC; the stopped state is hand-tested.
  * Word or long accesses to odd addresses: QEMU performs them, a 68000 takes an address error.
  * ABCD / SBCD / NBCD: QEMU leaves N and V unchanged. On the 68000 they are "undefined" but
    deterministic (they follow the result), so both are masked. Results for operands that
    are not valid BCD also differ; vectors keep only valid BCD operands.
  * DIVU / DIVS overflow: QEMU sets V only; the 68000 also sets N. N is masked for
    overflowing divisions.
  * CHK: QEMU leaves Z, V and C unchanged; they are undefined on the 68000 (this core clears
    them) and are masked.
  * Effective addresses that fall outside the 24-bit address space in QEMU's 32-bit view
    (the 68000 wraps them; unicorn reports unmapped memory). Discarded.
  * A handful of instruction instances where QEMU does not behave like a 68000; each is listed
    with its reason in pre_filter() and post_filter().
  * Cycle counts: QEMU has no notion of 68000 timing.
"""

import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile

MASK32 = 0xFFFFFFFF

# ------------------------------------------------------------------------------------------
# Deterministic state shared with the C++ test
# ------------------------------------------------------------------------------------------

EDGE_VALUES = [0x00000000, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x00008000, 0x00007FFF, 0x0000FFFF, 0x00000080]


class Rng:
    """xorshift32. The C++ test has the same generator."""

    def __init__(self, seed):
        self.x = (seed ^ 0x9E3779B9) & MASK32
        if self.x == 0:
            self.x = 1

    def next(self):
        x = self.x
        x ^= (x << 13) & MASK32
        x ^= x >> 17
        x ^= (x << 5) & MASK32
        self.x = x
        return x


def expand_seed(seed):
    """Returns (d[8], a[8], inactive_sp, ccr, interrupt_mask, pc)."""
    rng = Rng(seed)
    d = []
    for _ in range(8):
        r = rng.next()
        kind = rng.next() & 7
        if kind <= 2:
            value = r
        elif kind == 3:
            value = (r & 0xFFFF) | (0xFFFF0000 if r & 0x8000 else 0)
        elif kind == 4:
            value = r & 0xFF
        elif kind == 5:
            value = r & 0x3F
        elif kind == 6:
            value = EDGE_VALUES[r & 7]
        else:
            value = r & 0xFFFF
        d.append(value)
    a = []
    for i in range(8):
        r = rng.next()
        f = rng.next()
        value = 0x010000 + r % 0xFC0000
        if (f & 7) != 0 or i == 7:
            value &= ~1
        a.append(value)
    inactive_sp = (0x010000 + rng.next() % 0xFC0000) & ~1
    ccr = rng.next() & 0x1F
    interrupt_mask = rng.next() & 7
    pc = 0x002000 + (rng.next() % 0x7E0000) * 2
    return d, a, inactive_sp, ccr, interrupt_mask, pc


def memory_pattern_table():
    table = bytearray(65536)
    for i in range(65536):
        x = (i * 0x9E3779B1) & MASK32
        x ^= x >> 15
        x = (x * 0x85EBCA6B) & MASK32
        x ^= x >> 13
        table[i] = x >> 24
    return bytes(table)


PATTERN_LOW = memory_pattern_table()


def memory_pattern(address):
    """Initial content of memory. QEMU translates the code at the destination of a jump even
    when asked to run a single instruction, and its translator crashes on some line-F words
    when the CPU model has no FPU. Bytes at even addresses therefore never have $F in the
    upper nibble, so no word-aligned word of the pattern is a line-F opcode."""
    address &= 0xFFFFFF
    value = PATTERN_LOW[address & 0xFFFF] ^ (address >> 16)
    if (address & 1) == 0 and (value & 0xF0) == 0xF0:
        value ^= 0x80
    return value


def memory_image():
    image = bytearray(0x1000000)
    even = PATTERN_LOW[0::2]
    odd = PATTERN_LOW[1::2]
    for page in range(256):
        even_table = bytes(((b ^ page) ^ 0x80) if ((b ^ page) & 0xF0) == 0xF0 else (b ^ page) for b in range(256))
        odd_table = bytes(b ^ page for b in range(256))
        base = page << 16
        image[base:base + 0x10000:2] = even.translate(even_table)
        image[base + 1:base + 0x10000:2] = odd.translate(odd_table)
    return bytes(image)


# ------------------------------------------------------------------------------------------
# Opcode classification (written from the instruction set documentation, independently of the
# C++ decoder). classify() returns None for words that are not 68000 instructions.
# ------------------------------------------------------------------------------------------

DN, AN, IND, PI, PD, D16, IDX, AW, AL, PCD, PCI, IMM = range(12)
ALL = set(range(12))
DATA = ALL - {AN}
DATA_ALT = {DN, IND, PI, PD, D16, IDX, AW, AL}
MEM_ALT = DATA_ALT - {DN}
ALT = DATA_ALT | {AN}
CONTROL = {IND, D16, IDX, AW, AL, PCD, PCI}
CONTROL_ALT = {IND, D16, IDX, AW, AL}

CC_NAMES = ['T', 'F', 'HI', 'LS', 'CC', 'CS', 'NE', 'EQ', 'VC', 'VS', 'PL', 'MI', 'GE', 'LT', 'GT', 'LE']


class Form:
    def __init__(self, group, key, tokens, supervisor=False):
        self.group = group
        self.key = (group,) + tuple(key)
        self.tokens = tokens
        self.supervisor = supervisor


def ea_kind(mode, reg):
    return mode if mode < 7 else 7 + reg


def classify(op):
    line = op >> 12
    mode = (op >> 3) & 7
    reg = op & 7
    size = (op >> 6) & 3
    k = ea_kind(mode, reg)
    rx = (op >> 9) & 7
    bit8 = bool(op & 0x100)

    def ea(sz, m=mode, r=reg):
        return ('ea', m, r, sz)

    if line == 0:
        bit_names = ['BTST', 'BCHG', 'BCLR', 'BSET']
        if bit8:
            if mode == 1:
                return Form('MOVEP', (size,), [('disp16',)])
            allowed = DATA if size == 0 else DATA_ALT
            return Form(bit_names[size], ('dynamic', k), [ea(0)]) if k in allowed else None
        names = {0: 'ORI', 1: 'ANDI', 2: 'SUBI', 3: 'ADDI', 5: 'EORI', 6: 'CMPI'}
        if rx in (0, 1, 5):
            if (op & 0xFF) == 0x3C:
                return Form(names[rx] + '_CCR', (), [('imm', 0)])
            if (op & 0xFF) == 0x7C:
                return Form(names[rx] + '_SR', (), [('sr',)], supervisor=True)
        if rx in names:
            if size == 3 or k not in DATA_ALT:
                return None
            return Form(names[rx], (size, k), [('imm', size), ea(size)])
        if rx == 4:
            allowed = (DATA - {IMM}) if size == 0 else DATA_ALT
            return Form(bit_names[size], ('static', k), [('bit',), ea(0)]) if k in allowed else None
        return None

    if line in (1, 2, 3):
        sz = {1: 0, 3: 1, 2: 2}[line]
        dmode = (op >> 6) & 7
        dk = ea_kind(dmode, rx)
        if k > 11 or (sz == 0 and k == AN):
            return None
        if dmode == 1:
            if sz == 0:
                return None
            return Form('MOVEA', (sz, k), [ea(sz)])
        if dk not in DATA_ALT:
            return None
        return Form('MOVE', (sz, k, dk), [ea(sz), ea(sz, dmode, rx)])

    if line == 4:
        if bit8:
            if size == 2:
                return Form('CHK', (k,), [ea(1)]) if k in DATA else None
            if size == 3:
                return Form('LEA', (k,), [ea(2)]) if k in CONTROL else None
            return None
        sub = rx
        if sub == 0:
            if k not in DATA_ALT:
                return None
            if size == 3:
                return Form('MOVE_FROM_SR', (k,), [ea(1)])
            return Form('NEGX', (size, k), [ea(size)])
        if sub == 1:
            return Form('CLR', (size, k), [ea(size)]) if size != 3 and k in DATA_ALT else None
        if sub == 2:
            if size == 3:
                return Form('MOVE_TO_CCR', (k,), [ea(1)]) if k in DATA else None
            return Form('NEG', (size, k), [ea(size)]) if k in DATA_ALT else None
        if sub == 3:
            if size == 3:
                if k not in DATA:
                    return None
                return Form('MOVE_TO_SR', (k,), [('sr',)] if k == IMM else [ea(1)], supervisor=True)
            return Form('NOT', (size, k), [ea(size)]) if k in DATA_ALT else None
        if sub == 4:
            if size == 0:
                return Form('NBCD', (k,), [ea(0)]) if k in DATA_ALT else None
            if size == 1:
                if mode == 0:
                    return Form('SWAP', (), [])
                return Form('PEA', (k,), [ea(2)]) if k in CONTROL else None
            if mode == 0:
                return Form('EXT', (size,), [])
            return Form('MOVEM_TO_MEM', (size, k), [('list',), ea(size - 1)]) if k in (CONTROL_ALT | {PD}) else None
        if sub == 5:
            if op == 0x4AFC or k not in DATA_ALT:
                return None
            if size == 3:
                return Form('TAS', (k,), [ea(0)])
            return Form('TST', (size, k), [ea(size)])
        if sub == 6:
            if size < 2 or k not in (CONTROL | {PI}):
                return None
            return Form('MOVEM_TO_REG', (size, k), [('list',), ea(size - 1)])
        # sub == 7
        if size == 2:
            return Form('JSR', (k,), [ea(2)]) if k in CONTROL else None
        if size == 3:
            return Form('JMP', (k,), [ea(2)]) if k in CONTROL else None
        if size == 0:
            return None
        if mode in (0, 1):
            return Form('TRAP', (), [])
        if mode == 2:
            return Form('LINK', (reg == 7,), [('disp16',)])
        if mode == 3:
            return Form('UNLK', (reg == 7,), [])
        if mode in (4, 5):
            return Form('MOVE_USP', (mode,), [], supervisor=True)
        if mode == 6:
            simple = {0: 'RESET', 1: 'NOP', 2: 'STOP', 3: 'RTE', 5: 'RTS', 6: 'TRAPV', 7: 'RTR'}
            if reg not in simple:
                return None
            name = simple[reg]
            tokens = [('sr',)] if name == 'STOP' else []
            return Form(name, (), tokens, supervisor=name in ('RESET', 'STOP', 'RTE'))
        return None

    if line == 5:
        if size == 3:
            cc = (op >> 8) & 15
            if mode == 1:
                return Form('DBcc', (cc,), [('branch16',)])
            return Form('Scc', (cc, k), [ea(0)]) if k in DATA_ALT else None
        allowed = DATA_ALT if size == 0 else ALT
        if k not in allowed:
            return None
        return Form('SUBQ' if bit8 else 'ADDQ', (size, k), [ea(size)])

    if line == 6:
        cc = (op >> 8) & 15
        name = 'BRA' if cc == 0 else 'BSR' if cc == 1 else 'Bcc'
        wide = (op & 0xFF) == 0
        return Form(name, (cc, wide), [('branch16',)] if wide else [])

    if line == 7:
        return None if bit8 else Form('MOVEQ', (), [])

    if line in (8, 9, 0xB, 0xC, 0xD):
        base = {8: 'OR', 9: 'SUB', 0xB: 'CMP', 0xC: 'AND', 0xD: 'ADD'}[line]
        if size == 3:
            if line in (9, 0xB, 0xD):
                return Form(base + 'A', (bit8, k), [ea(2 if bit8 else 1)]) if k <= 11 else None
            if k not in DATA:
                return None
            if line == 8:
                return Form('DIVS' if bit8 else 'DIVU', (k,), [ea(1)])
            return Form('MULS' if bit8 else 'MULU', (k,), [ea(1)])
        if bit8:
            if line == 8 and mode < 2:
                return Form('SBCD', (mode,), []) if size == 0 else None
            if line == 0xC and mode < 2:
                if size == 0:
                    return Form('ABCD', (mode,), [])
                if size == 1 or mode == 1:
                    return Form('EXG', (size, mode), [])
                return None
            if line in (9, 0xD) and mode < 2:
                return Form(base + 'X', (size, mode), [])
            if line == 0xB:
                if mode == 1:
                    return Form('CMPM', (size,), [])
                return Form('EOR', (size, k), [ea(size)]) if k in DATA_ALT else None
            return Form(base, (size, 'to_mem', k), [ea(size)]) if k in MEM_ALT else None
        allowed = DATA if line in (8, 0xC) else ALL
        if k not in allowed or (size == 0 and k == AN):
            return None
        return Form(base, (size, 'to_reg', k), [ea(size)])

    if line == 0xE:
        kinds = ['AS', 'LS', 'ROX', 'RO']
        direction = 'L' if bit8 else 'R'
        if size == 3:
            if (op & 0x800) or k not in MEM_ALT:
                return None
            return Form(kinds[rx & 3] + direction, ('mem', k), [ea(1)])
        return Form(kinds[(op >> 3) & 3] + direction, (size, bool(op & 0x20)), [])

    return None


# ------------------------------------------------------------------------------------------
# Building one instruction instance
# ------------------------------------------------------------------------------------------

def brief_extension(rng):
    # Bit 8 selects the 68020 full format, which QEMU honours even for its 68000 model; the
    # real 68000 ignores it. Keep it clear. The scale bits (9-10) are also ignored by a 68000
    # but honoured by QEMU, so they stay clear as well.
    return rng.next() & 0xF8FF


def build_extension_words(form, rng):
    words = []
    for token in form.tokens:
        kind = token[0]
        if kind == 'imm':
            size = token[1]
            if size == 2:
                value = rng.next()
                words += [value >> 16, value & 0xFFFF]
            elif size == 1:
                words.append(rng.next() & 0xFFFF)
            else:
                # The upper byte of a byte immediate is ignored by the processor.
                words.append(rng.next() & 0xFFFF)
        elif kind == 'sr':
            # Only implemented SR bits, and never the trace bit (QEMU would trace).
            words.append(rng.next() & 0x271F)
        elif kind == 'bit':
            words.append(rng.next() & 0x00FF)
        elif kind == 'list':
            value = rng.next() & 0xFFFF
            if rng.next() & 1:
                value &= rng.next() & 0xFFFF
            words.append(value)
        elif kind == 'disp16':
            words.append(rng.next() & 0xFFFF)
        elif kind == 'branch16':
            words.append(rng.next() & 0xFFFE)
        elif kind == 'ea':
            _, mode, reg, size = token
            k = ea_kind(mode, reg)
            mostly_even = 0xFFFE if (size != 0 and (rng.next() & 7)) else 0xFFFF
            if k in (D16, PCD):
                words.append(rng.next() & mostly_even)
            elif k in (IDX, PCI):
                words.append(brief_extension(rng))
            elif k == AW:
                words.append(rng.next() & mostly_even)
            elif k == AL:
                value = (0x000100 + rng.next() % 0xFFFE00) & (0xFFFF0000 | mostly_even)
                words += [value >> 16, value & 0xFFFF]
            elif k == IMM:
                if size == 2:
                    value = rng.next()
                    words += [value >> 16, value & 0xFFFF]
                else:
                    words.append(rng.next() & 0xFFFF)
        else:
            raise AssertionError(kind)
    return words


# Condition code bits; a vector can mark some of them as not comparable (see post_filter).
FLAG_C, FLAG_V, FLAG_Z, FLAG_N = 1, 2, 4, 8


# ------------------------------------------------------------------------------------------
# Unicorn harness
# ------------------------------------------------------------------------------------------

# QEMU translates past the instruction under test until something ends the block, and its
# translator can crash on the pseudo-random words that would otherwise follow. Every vector's
# instruction is therefore followed by these words (BRA.S to itself, four times); the C++ test
# places the same words.
TRAILER_WORDS = [0x60FE] * 4
FLUSH_ADDRESS = 0x10000000


class Reference:
    def __init__(self):
        import unicorn
        from unicorn import m68k_const as mc
        self.unicorn = unicorn
        self.mc = mc
        uc = unicorn.Uc(unicorn.UC_ARCH_M68K, unicorn.UC_MODE_BIG_ENDIAN)
        uc.ctl_set_cpu_model(mc.UC_CPU_M68K_M68000)
        uc.mem_map(0, 0x1000000)
        # abs.w and negative displacements reach the top of QEMU's 32-bit space; on the 68000
        # that is the top of the 24-bit space.
        uc.mem_map(0xFFFF0000, 0x10000)
        image = memory_image()
        uc.mem_write(0, image)
        uc.mem_write(0xFFFF0000, image[0xFF0000:])
        # QEMU evaluates condition codes lazily and unicorn's SR register read does not
        # flush them. Running ORI #0,CCR afterwards forces them into SR. The helper lives
        # outside the 24-bit space so no test instruction can see it.
        uc.mem_map(FLUSH_ADDRESS, 0x1000)
        uc.mem_write(FLUSH_ADDRESS, bytes.fromhex('003C000060FE60FE'))
        self.accesses = []
        uc.hook_add(unicorn.UC_HOOK_MEM_READ | unicorn.UC_HOOK_MEM_WRITE, self._on_access)
        self.uc = uc

    def _on_access(self, uc, access, address, size, value, user):
        self.accesses.append((access == self.unicorn.UC_MEM_WRITE, address, size, value))

    def _restore(self, address, length):
        for i in range(length):
            a = (address + i) & MASK32
            if not (a < 0x1000000 or a >= 0xFFFF0000):
                continue
            self.uc.mem_write(a, bytes([memory_pattern(a)]))
            if (a & 0xFFFFFF) >= 0xFF0000:
                # Keep the two views of the top 64K identical.
                other = (a & 0xFFFFFF) if a >= 0xFFFF0000 else (a | 0xFF000000)
                self.uc.mem_write(other, bytes([memory_pattern(a)]))

    def run(self, seed, supervisor, words):
        """Returns None when the case is unusable, else (pc, sr, regs[17], writes{addr: byte})."""
        uc, mc = self.uc, self.mc
        d, a, inactive_sp, ccr, interrupt_mask, pc = expand_seed(seed)
        sr = ccr | ((0x2000 | (interrupt_mask << 8)) if supervisor else 0)
        code = b''.join(struct.pack('>H', w) for w in words + TRAILER_WORDS)

        uc.reg_write(mc.UC_M68K_REG_SR, sr ^ 0x2000)
        uc.reg_write(mc.UC_M68K_REG_A7, inactive_sp)
        uc.reg_write(mc.UC_M68K_REG_SR, sr)
        for i in range(8):
            uc.reg_write(mc.UC_M68K_REG_D0 + i, d[i])
            uc.reg_write(mc.UC_M68K_REG_A0 + i, a[i])
        uc.reg_write(mc.UC_M68K_REG_PC, pc)
        uc.mem_write(pc, code)
        uc.ctl_remove_cache(pc, pc + 16)
        self.accesses.clear()

        ok = True
        try:
            uc.emu_start(pc, 0xFFFFFFF0, count=1)
        except self.unicorn.UcError:
            ok = False

        writes = {}
        for is_write, address, size, value in self.accesses:
            if size > 1 and (address & 1):
                ok = False
            if not (address < 0x1000000 or address >= 0xFFFF0000):
                ok = False
            if is_write:
                for i in range(size):
                    byte = (value >> (8 * (size - 1 - i))) & 0xFF
                    writes[(address + i) & 0xFFFFFF] = byte

        result = None
        if ok:
            final_pc = uc.reg_read(mc.UC_M68K_REG_PC)
            count_before = len(self.accesses)
            uc.emu_start(FLUSH_ADDRESS, 0xFFFFFFF0, count=1)
            assert len(self.accesses) == count_before
            final_sr = uc.reg_read(mc.UC_M68K_REG_SR)
            regs = [uc.reg_read(mc.UC_M68K_REG_D0 + i) for i in range(8)]
            regs += [uc.reg_read(mc.UC_M68K_REG_A0 + i) for i in range(8)]
            uc.reg_write(mc.UC_M68K_REG_SR, final_sr ^ 0x2000)
            regs.append(uc.reg_read(mc.UC_M68K_REG_A7))
            result = (final_pc, final_sr, regs, writes)

        for is_write, address, size, value in self.accesses:
            if is_write:
                self._restore(address, size)
        self._restore(pc, len(code))
        return result


# ------------------------------------------------------------------------------------------
# Known QEMU / 68000 differences (see the module docstring)
# ------------------------------------------------------------------------------------------

def is_valid_bcd(value):
    return (value & 0x0F) <= 9 and (value & 0xF0) <= 0x90


def read_initial(address, size, pc, words):
    words = words + TRAILER_WORDS
    value = 0
    for i in range(size):
        a = (address + i) & 0xFFFFFF
        offset = a - pc
        if 0 <= offset < 2 * len(words):
            byte = (words[offset // 2] >> (8 if offset % 2 == 0 else 0)) & 0xFF
        else:
            byte = memory_pattern(a)
        value = (value << 8) | byte
    return value


def pre_filter(form, op, words):
    """True for instruction instances where QEMU is known not to behave like an MC68000."""
    group = form.group
    mode, reg, rx = (op >> 3) & 7, op & 7, (op >> 9) & 7
    if (op >> 12) == 6 and (op & 1):
        # Branch with an odd 8-bit displacement: an address error on the 68000 once the
        # target is fetched; QEMU carries on at the odd address.
        return True
    if group in ('ADDX', 'SUBX', 'ABCD', 'SBCD') and (op & 8) and ((op >> 6) & 3) == 0 and 7 in (reg, rx):
        # Byte-sized -(A7): the 68000 moves the stack pointer by 2 to keep it even. QEMU
        # does so for the general addressing modes but not for these instructions.
        return True
    if group in ('ASL', 'ASR', 'LSL', 'LSR') and ((op >> 6) & 3) == 3 and ((op >> 3) & 1) != ((op >> 9) & 1):
        # Memory shifts: QEMU (5.0, as embedded in unicorn 2.1) takes "logical vs arithmetic"
        # from bit 3 of the opcode as in the register form, but in the memory form that bit
        # belongs to the addressing mode; the type is in bits 10-9. Only the instances where
        # both readings agree are usable.
        return True
    if group == 'JSR' and mode == 2 and reg == 7:
        # JSR (A7): the 68000 computes the target before pushing the return address; QEMU
        # uses the stack pointer after the push.
        return True
    if group in ('LINK', 'UNLK') and reg == 7:
        # LINK A7 stacks the decremented stack pointer and UNLK A7 ends with A7 loaded from
        # the stack on the 68000; QEMU does neither.
        return True
    if group == 'MOVEM_TO_MEM' and mode == 4 and (words[1] & (1 << (7 - reg))):
        # MOVEM to -(An) with An in the list: the 68000 and 68010 store the initial value
        # of An, QEMU stores the 68020's decremented value.
        return True
    if group == 'MOVE_TO_SR' and mode in (3, 4) and reg == 7:
        # MOVE (A7)+,SR that drops to user mode: the increment belongs to the supervisor
        # stack pointer the operand was read through; QEMU applies it to the user one.
        return True
    return False


def post_filter(form, op, seed, supervisor, words, reference, result):
    """Applies the documented exclusions. Returns (accept, ccr_bits_to_ignore)."""
    group = form.group
    d, a, inactive_sp, ccr, interrupt_mask, pc = expand_seed(seed)
    final_pc, final_sr, regs, writes = result

    if (final_sr & ~0xA71F) != 0:
        # QEMU can set SR bits that do not exist on the 68000 (M, and the T0 trace bit).
        return False, 0

    if group in ('ABCD', 'SBCD', 'NBCD'):
        # Operands: register forms use the low bytes of the registers, memory forms the bytes
        # the instruction read.
        if group == 'NBCD':
            mode, reg = (op >> 3) & 7, op & 7
            if mode == 0:
                operands = [d[reg] & 0xFF]
            else:
                operands = [read_initial(address, 1, pc, words) for is_write, address, size, value in reference.last_accesses if not is_write]
        elif op & 8:
            operands = [read_initial(address, 1, pc, words) for is_write, address, size, value in reference.last_accesses if not is_write]
        else:
            operands = [d[op & 7] & 0xFF, d[(op >> 9) & 7] & 0xFF]
        if not operands or not all(is_valid_bcd(v) for v in operands):
            return False, 0
        return True, FLAG_N | FLAG_V

    if group in ('DIVU', 'DIVS'):
        if final_sr & FLAG_V:
            return True, FLAG_N
        return True, 0

    if group == 'CHK':
        return True, FLAG_Z | FLAG_V | FLAG_C

    if group == 'ASL' and ((op >> 6) & 3) == 3:
        # QEMU computes V for the memory form from a value that was not sign extended from
        # 16 bits, so it never reports the overflow.
        return True, FLAG_V

    return True, 0


# ------------------------------------------------------------------------------------------
# objdump cross-check
# ------------------------------------------------------------------------------------------

def objdump_lengths():
    """Instruction length of every opcode per GNU objdump (-m68000); 0 where it gives up."""
    slot = 16
    blob = bytearray()
    for op in range(65536):
        blob += struct.pack('>H', op) + b'\x4e\x71' * (slot // 2 - 1)
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, 'opcodes.bin')
        with open(path, 'wb') as f:
            f.write(blob)
        text = subprocess.run(
            ['m68k-linux-gnu-objdump', '-D', '-b', 'binary', '-m', 'm68k:68000', '-w', path],
            check=True, capture_output=True, text=True).stdout
    lengths = bytearray(65536)
    line_re = re.compile(r'^\s*([0-9a-f]+):\s+((?:[0-9a-f]{4} )+)\s*(\S+)')
    for line in text.splitlines():
        m = line_re.match(line)
        if not m:
            continue
        address = int(m.group(1), 16)
        if address % slot != 0:
            continue
        if m.group(3).startswith('.short'):
            continue
        lengths[address // slot] = 2 * len(m.group(2).split())

    # Places where objdump accepts more than the MC68000 does:
    #  * line F: it decodes coprocessor / 68040 mnemonics regardless of the selected CPU
    #  * $4AFC is the ILLEGAL instruction (it always traps), $4AFD decodes as CPU32 "bgnd"
    #  * ADDQ.B / SUBQ.B to an address register (byte size is not allowed there)
    for op in range(0xF000, 0x10000):
        lengths[op] = 0
    lengths[0x4AFC] = 0
    lengths[0x4AFD] = 0
    for op in range(0x5000, 0x6000):
        if (op & 0xC0) == 0 and (op & 0x38) == 0x08:
            lengths[op] = 0
    return lengths


# ------------------------------------------------------------------------------------------
# Main
# ------------------------------------------------------------------------------------------

# Forms whose outcome depends heavily on the data get more instances.
HEAVY_GROUPS = {'DIVU', 'DIVS', 'MULU', 'MULS', 'ABCD', 'SBCD', 'NBCD', 'ASL', 'ASR', 'LSL', 'LSR',
                'ROXL', 'ROXR', 'ROL', 'ROR', 'ADDX', 'SUBX', 'NEGX', 'CMPM', 'CHK', 'MOVEP', 'EXG', 'SWAP',
                'EXT', 'MOVEQ', 'LINK', 'UNLK', 'RTS', 'RTR', 'NOP', 'TRAPV', 'MOVE_USP', 'DBcc', 'Bcc', 'BRA',
                'BSR', 'ORI_CCR', 'ANDI_CCR', 'EORI_CCR', 'ORI_SR', 'ANDI_SR', 'EORI_SR', 'RESET'}


def generate_form(reference, members, form_index, per_form, skip, progress):
    """Produces the vectors of one instruction form. Returns (vectors, attempts)."""
    group = members[0][1].group
    wanted = per_form * (4 if group in HEAVY_GROUPS else 1)
    vectors = []
    pick = Rng(0x68000 + form_index * 7919)
    attempt = 0
    max_attempts = wanted * 600
    while len(vectors) < wanted and attempt < max_attempts:
        attempt += 1
        # Walk the register permutations of the form evenly, then at random.
        if attempt <= len(members):
            op, form = members[(attempt - 1) * max(1, len(members) // wanted) % len(members)]
        else:
            op, form = members[pick.next() % len(members)]
        seed = pick.next()
        supervisor = form.supervisor or (pick.next() & 15) == 0
        words = [op] + build_extension_words(form, pick)
        if attempt in skip:
            continue
        if pre_filter(form, op, words):
            continue
        progress.value = attempt
        result = reference.run(seed, supervisor, words)
        if result is None:
            continue
        if result[0] & 1:
            # Odd PC after a jump or return, same story.
            continue
        accept, ignore = post_filter(form, op, seed, supervisor, words, reference, result)
        if not accept:
            continue
        vectors.append((seed, supervisor, words, result, ignore))
    return vectors, attempt


class Worker:
    """Runs the reference in a child process. QEMU's translator occasionally crashes outright
    on the code it finds at the destination of a jump (it translates there even though only one
    instruction is executed). When the child dies the attempt it was on is discarded and the
    form is generated again without it, which keeps the output deterministic."""

    def __init__(self, forms, form_keys, per_form):
        import multiprocessing
        self.context = multiprocessing.get_context('fork')
        self.forms = forms
        self.form_keys = form_keys
        self.per_form = per_form
        self.progress = self.context.Value('i', 0)
        self.process = None
        self.restart()

    def restart(self):
        if self.process is not None:
            self.process.join()
        self.connection, child_connection = self.context.Pipe()
        self.process = self.context.Process(target=self._serve, args=(child_connection,), daemon=True)
        self.process.start()
        child_connection.close()

    def _serve(self, connection):
        reference = Reference()
        reference.last_accesses = reference.accesses
        while True:
            message = connection.recv()
            if message is None:
                return
            form_index, skip = message
            members = self.forms[self.form_keys[form_index]]
            connection.send(generate_form(reference, members, form_index, self.per_form, skip, self.progress))

    def generate(self, form_index, skip):
        self.connection.send((form_index, skip))
        try:
            return self.connection.recv()
        except EOFError:
            return None

    def stop(self):
        self.connection.send(None)
        self.process.join()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    here = os.path.dirname(os.path.abspath(__file__))
    parser.add_argument('--out', default=os.path.join(here, '..', 'Slapshot-Tests', 'data', 'M68000'))
    parser.add_argument('--per-form', type=int, default=40, help='vectors per instruction form')
    parser.add_argument('--no-objdump', action='store_true', help='skip OpcodeLengths.bin')
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)

    forms = {}
    for op in range(65536):
        form = classify(op)
        if form is not None:
            forms.setdefault(form.key, []).append((op, form))
    valid_count = sum(len(v) for v in forms.values())
    print(f'{valid_count} valid opcodes in {len(forms)} forms')

    if not args.no_objdump:
        lengths = objdump_lengths()
        mismatches = [op for op in range(65536) if (classify(op) is not None) != (lengths[op] != 0)]
        # Line A and line F are "instructions" for neither; anything else here is a
        # disagreement between this script and objdump and needs a look.
        print(f'objdump: {sum(1 for v in lengths if v)} valid opcodes, {len(mismatches)} classification mismatches')
        for op in mismatches[:40]:
            print(f'  ${op:04X}: script={"valid" if classify(op) else "illegal"} objdump length={lengths[op]}')
        with open(os.path.join(args.out, 'OpcodeLengths.bin'), 'wb') as f:
            f.write(lengths)

    form_keys = sorted(forms, key=repr)
    groups = {}
    skipped_forms = []
    attempts_total = 0
    crashes = 0
    worker = Worker(forms, form_keys, args.per_form)
    for form_index, key in enumerate(form_keys):
        skip = set()
        while True:
            reply = worker.generate(form_index, skip)
            if reply is not None:
                break
            # QEMU crashed the worker on this attempt (see Worker); leave it out and redo the form.
            skip.add(worker.progress.value)
            crashes += 1
            worker.restart()
        vectors, attempts = reply
        attempts_total += attempts
        if vectors:
            groups.setdefault(forms[key][0][1].group, []).extend(vectors)
        else:
            skipped_forms.append(key)
    worker.stop()
    print(f'{crashes} attempts crashed the reference and were discarded')

    # Serialise.
    total = sum(len(v) for v in groups.values())
    out = bytearray(b'SSM68KV1')
    out += struct.pack('>I', total)
    names = sorted(groups)
    out += struct.pack('>H', len(names))
    for name in names:
        encoded = name.encode('ascii')
        out += struct.pack('>B', len(encoded)) + encoded + struct.pack('>I', len(groups[name]))
    for name in names:
        for seed, supervisor, words, (final_pc, final_sr, regs, writes), ignore in groups[name]:
            d, a, inactive_sp, ccr, interrupt_mask, pc = expand_seed(seed)
            initial = d + a + [inactive_sp]
            # If the instruction switched between user and supervisor mode the two stack
            # pointers trade places in this layout (index 15 is always the active one).
            initial_sr = ccr | ((0x2000 | (interrupt_mask << 8)) if supervisor else 0)
            if (initial_sr ^ final_sr) & 0x2000:
                initial[15], initial[16] = initial[16], initial[15]
            out += struct.pack('>BIB', (1 if supervisor else 0) | (ignore << 1), seed, len(words))
            for w in words:
                out += struct.pack('>H', w)
            out += struct.pack('>IH', final_pc, final_sr)
            mask = 0
            values = b''
            for i in range(17):
                if regs[i] != initial[i]:
                    mask |= 1 << i
                    values += struct.pack('>I', regs[i])
            out += struct.pack('>I', mask) + values
            out += struct.pack('>B', len(writes))
            for address in sorted(writes):
                out += struct.pack('>I', (address << 8) | writes[address])
    with open(os.path.join(args.out, 'Vectors.bin'), 'wb') as f:
        f.write(out)

    print(f'{total} vectors, {len(out)} bytes, {attempts_total} attempts')
    for name in names:
        print(f'  {name:14s} {len(groups[name])}')
    covered = set(names)
    all_groups = sorted({k[0] for k in forms})
    print('groups without vectors:', ', '.join(g for g in all_groups if g not in covered) or 'none')
    print(f'{len(skipped_forms)} forms without vectors:')
    for key in skipped_forms:
        print('  ', key)
    return 0


if __name__ == '__main__':
    sys.exit(main())
