#!/usr/bin/env python3
"""Generates the differential test vectors for Slapshot's Z80 core.

The oracle is the independent `z80` Python package (https://github.com/kosarev/z80, tested with
version 1.2.0; `pip install z80`). Every case executes exactly one instruction (or one interrupt
entry) from a pseudo-random machine state and records the resulting state, the bus writes, the port
accesses and the T-states. Everything is derived from fixed seeds, so the output is reproducible
byte for byte.

    python3 tools/GenerateZ80Vectors.py                  # rewrite Slapshot-Tests/data/Z80
    python3 tools/GenerateZ80Vectors.py --output DIR
    python3 tools/GenerateZ80Vectors.py --no-disassembly # skip the part that needs z80asm

Output files (all integers little-endian):

  Base.vec CB.vec ED.vec DD.vec FD.vec DDCB.vec FDCB.vec Interrupt.vec
      "SSZ8", u8 version, u8 group, u16 0, u32 case count, then per case:
        u32 seed, u8 opcode,
        u16 mask of changed 16-bit registers (bit n = register n in the order AF BC DE HL AF' BC'
            DE' HL' IX IY SP PC WZ; bit 13 = I or the flip-flop byte changed),
        u16 new value for every set bit 0..12, u8 new R, [u8 I, u8 flip-flops if bit 13],
        u8 T-states, u8 event count, then per event u8 kind (0 memory write, 1 port write,
        2 port read), u16 address, u8 value.
      The flip-flop byte is IFF1 | IFF2 << 1 | IM << 2 | halted << 4 | "EI just executed" << 5.

  Checksums.vec
      "SSZC", u8 version, u8 0, u16 0, u32 block count, then per block:
        u8 group, u8 opcode, u8 mode (0 random, 1 every value of AF), u8 0,
        u32 first case index, u32 case count, u32 FNV-1a hash over the full results.
      The bulk of the coverage: many more cases per opcode than the detailed files hold, stored
      as one hash per opcode.

  Disassembly.txt
      "hex bytes|text" lines for the disassembler test. The text is produced from the instruction
      templates in this file and the bytes by assembling that text with z80asm, so neither side
      comes from Slapshot's own disassembler.

The initial state of a case is a pure function of (seed, group, opcode); MakeCase below and
MakeCase in Slapshot-Tests/src/MegaDrive/Z80Tests.cpp must stay identical.

Where the oracle and Slapshot deliberately differ
-------------------------------------------------
The oracle predates some hardware research. In the cases below Slapshot follows what is documented
for real Zilog NMOS parts instead, so the oracle cannot vouch for them; each is also covered by a
hand-written test with literal expected values in Z80Tests.cpp.

 1. SCF/CCF: the oracle derives the undocumented X/Y flags from A alone. On hardware that is the
    result only when the previous instruction modified the flags (Q == F); otherwise the old F is
    OR-ed in. No oracle output is altered: the vectors are replayed with Q preset to F.

 2. LDIR/LDDR/CPIR/CPDR while repeating (the instruction is going to execute again): X/Y hold
    bits 13 and 11 of the instruction's address, not the values the single-shot forms produce.

 3. INIR/INDR/OTIR/OTDR while repeating: X/Y likewise come from the instruction's address, and
    H and P/V are modified by the internal PC adjustment (see ApplyHardwareCorrections).

 4. INI/IND/INIR/INDR: MEMPTR (WZ) is BC+1 / BC-1 computed from BC *before* B is decremented.
    The oracle uses the decremented B.

For 2-4 the oracle's result is patched by ApplyHardwareCorrections before it is written, so every
other field of those cases (registers, timing, bus activity, remaining flags) is still the
oracle's. The patched bits are consequently checked against this file's statement of the rule,
not against an independent implementation.
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

import z80

MASK32 = 0xFFFFFFFF

GROUP_NAMES = ['Base', 'CB', 'ED', 'DD', 'FD', 'DDCB', 'FDCB', 'Interrupt']
GROUP_BASE, GROUP_CB, GROUP_ED, GROUP_DD, GROUP_FD, GROUP_DDCB, GROUP_FDCB, GROUP_INTERRUPT = range(8)

DETAILED_CASES_PER_OPCODE = 48
CHECKSUM_CASES_PER_OPCODE = 4000
DETAILED_INTERRUPT_CASES = 1200
CHECKSUM_INTERRUPT_CASES = 40000

# Opcodes whose result depends on A and F only: checked for all 65536 values of AF.
EXHAUSTIVE_AF = [
    (GROUP_BASE, 0x07), (GROUP_BASE, 0x0F), (GROUP_BASE, 0x17), (GROUP_BASE, 0x1F),
    (GROUP_BASE, 0x27), (GROUP_BASE, 0x2F), (GROUP_BASE, 0x37), (GROUP_BASE, 0x3F),
    (GROUP_ED, 0x44),
]
EXHAUSTIVE_INDEX_BASE = 0x10000000

EVENT_MEMORY_WRITE, EVENT_PORT_WRITE, EVENT_PORT_READ = range(3)

# Layout of the oracle's state image (see z80/_machine.py): BC DE HL AF PC SP WZ last-read-address,
# u32 ticks-to-stop, u32 frame-tick, IX IY BC' DE' HL' AF' IR, then IFF1 IFF2 int-disabled halted
# int-mode index-register-kind, followed by 64 KiB of memory.
STATE_FORMAT = '<8HII7H6B'
STATE_SIZE = struct.calcsize(STATE_FORMAT)


def Mix(x):
    x ^= x >> 16
    x = (x * 0x7FEB352D) & MASK32
    x ^= x >> 15
    x = (x * 0x846CA68B) & MASK32
    x ^= x >> 16
    return x


def CaseSeed(group, opcode, index):
    seed = Mix((((group << 8) | opcode) * 0x9E3779B1 + index) & MASK32)
    return seed if seed != 0 else 1


def MemoryByte(memorySeed, address):
    return Mix(memorySeed ^ ((address * 0x9E3779B1) & MASK32)) >> 24


def PortByte(memorySeed, port):
    return Mix(memorySeed ^ 0x5F356495 ^ ((port * 0x9E3779B1) & MASK32)) >> 24


class Case:
    __slots__ = ('Registers', 'I', 'R', 'IFF1', 'IFF2', 'InterruptMode', 'Halted', 'Vector',
                 'MemorySeed', 'Code')


def MakeCase(seed, group, opcode):
    state = seed

    def Next():
        nonlocal state
        state ^= (state << 13) & MASK32
        state ^= state >> 17
        state ^= (state << 5) & MASK32
        return state

    case = Case()
    # AF BC DE HL AF' BC' DE' HL' IX IY SP PC WZ
    registers = [(Next() >> 8) & 0xFFFF for _ in range(13)]
    case.I = (Next() >> 8) & 0xFF
    case.R = (Next() >> 8) & 0xFF
    misc = Next()
    case.IFF1 = (misc >> 8) & 1
    case.IFF2 = (misc >> 9) & 1
    case.InterruptMode = ((misc >> 10) & 0xFF) % 3
    case.Halted = 0
    case.Vector = 0xFF
    displacement = (Next() >> 8) & 0xFF
    case.MemorySeed = Next()

    # Steer a share of the cases towards the values that select special behaviour.
    bias = (Next() >> 8) & 15
    if bias == 0:
        registers[1] = 0x0001
    elif bias == 1:
        registers[1] = (registers[1] & 0x00FF) | 0x0100
    elif bias == 2:
        registers[1] = 0x0000
    elif bias == 3:
        registers[0] &= 0x00FF
    elif bias == 4:
        registers[0] &= 0xFF00
    elif bias == 5:
        registers[0] |= 0x00FF
    elif bias == 6:
        registers[1] = 0x0002
    elif bias == 7:
        # A equals the byte at (HL): CPI/CPIR and friends find a match.
        registers[0] = (registers[0] & 0x00FF) | (MemoryByte(case.MemorySeed, registers[3]) << 8)

    if group == GROUP_BASE:
        case.Code = (opcode,)
    elif group == GROUP_CB:
        case.Code = (0xCB, opcode)
    elif group == GROUP_ED:
        case.Code = (0xED, opcode)
    elif group == GROUP_DD:
        case.Code = (0xDD, opcode)
    elif group == GROUP_FD:
        case.Code = (0xFD, opcode)
    elif group == GROUP_DDCB:
        case.Code = (0xDD, 0xCB, displacement, opcode)
    elif group == GROUP_FDCB:
        case.Code = (0xFD, 0xCB, displacement, opcode)
    else:
        # An interrupt request arriving with interrupts enabled, half of the time while halted.
        case.Code = ()
        case.IFF1 = 1
        case.Halted = (misc >> 18) & 1
        # The oracle ignores the bus in IM 0 and always executes RST 38h, which is what a
        # floating (0xFF) bus produces.
        if case.InterruptMode == 2:
            case.Vector = (misc >> 19) & 0xFF
        # When the bytes at PC happen to be a repeating block instruction (ED Bx) the oracle
        # assumes that instruction was interrupted mid-repeat and rewrites MEMPTR, although
        # nothing of the kind was executing. Keep PC off ED bytes so the case cannot arise;
        # a block instruction really being interrupted is covered by hand-written tests.
        while MemoryByte(case.MemorySeed, registers[11]) == 0xED:
            registers[11] = (registers[11] + 1) & 0xFFFF

    case.Registers = registers
    return case


class Oracle:
    def __init__(self):
        self.Machine = z80.Z80Machine()
        machine = self.Machine
        self.Image = machine.get_state_view()
        assert len(self.Image) == STATE_SIZE + 0x10000, len(self.Image)
        machine.mark_addrs(0, 0x10000, machine.READ_MARK | machine.WRITE_MARK)
        machine.set_read_callback(self.OnRead)
        machine.set_write_callback(self.OnWrite)
        machine.set_input_callback(self.OnInput)
        machine.set_output_callback(self.OnOutput)
        machine.set_get_int_vector_callback(self.OnVector)
        self.Written = {}
        self.Overlay = {}
        self.Events = []
        self.MemorySeed = 0
        self.Vector = 0xFF

    def OnRead(self, address):
        value = self.Written.get(address)
        if value is not None:
            return value
        value = self.Overlay.get(address)
        if value is not None:
            return value
        return MemoryByte(self.MemorySeed, address)

    def OnWrite(self, address, value):
        self.Written[address] = value
        self.Events.append((EVENT_MEMORY_WRITE, address, value))

    def OnInput(self, port):
        value = PortByte(self.MemorySeed, port)
        self.Events.append((EVENT_PORT_READ, port, value))
        return value

    def OnOutput(self, port, value):
        self.Events.append((EVENT_PORT_WRITE, port, value))

    def OnVector(self):
        return self.Vector

    def Run(self, case, group):
        """Returns (registers, I, R, flip-flop byte, T-states, events) after one instruction."""
        af, bc, de, hl, af2, bc2, de2, hl2, ix, iy, sp, pc, wz = case.Registers
        struct.pack_into(STATE_FORMAT, self.Image, 0,
                         bc, de, hl, af, pc, sp, wz, 0, 0, 0,
                         ix, iy, bc2, de2, hl2, af2, (case.I << 8) | case.R,
                         case.IFF1, case.IFF2, 0, case.Halted, case.InterruptMode, 0)
        self.Written = {}
        self.Overlay = {(pc + offset) & 0xFFFF: byte for offset, byte in enumerate(case.Code)}
        self.Events = []
        self.MemorySeed = case.MemorySeed
        self.Vector = case.Vector

        machine = self.Machine
        if group == GROUP_INTERRUPT:
            machine.on_handle_active_int()
        else:
            # The oracle treats a DD/FD prefix as a step of its own; keep going until the
            # instruction it applies to has run.
            for _ in range(256):
                machine.ticks_to_stop = 1
                machine.run()
                if self.Image[STATE_SIZE - 1] == 0:
                    break
            else:
                raise RuntimeError('prefix chain did not end')

        (bc, de, hl, af, pc, sp, wz, _, _, ticks, ix, iy, bc2, de2, hl2, af2, ir,
         iff1, iff2, intDisabled, halted, interruptMode, _) = struct.unpack_from(STATE_FORMAT, self.Image, 0)
        registers = [af, bc, de, hl, af2, bc2, de2, hl2, ix, iy, sp, pc, wz]
        flipFlops = iff1 | (iff2 << 1) | (interruptMode << 2) | (halted << 4) | (intDisabled << 5)
        assert ticks < 256 and len(self.Events) < 256
        ApplyHardwareCorrections(case, registers, self.Events)
        return registers, ir >> 8, ir & 0xFF, flipFlops, ticks, self.Events


def EvenParity(value):
    return bin(value & 0xFF).count('1') % 2 == 0


def ApplyHardwareCorrections(case, registers, events):
    """Patches the oracle's result where it is known to differ from hardware (see the top of
    this file, points 2 to 4). `registers` is modified in place."""
    overlay = {(case.Registers[11] + offset) & 0xFFFF: byte for offset, byte in enumerate(case.Code)}

    def Initial(address):
        address &= 0xFFFF
        return overlay.get(address, MemoryByte(case.MemorySeed, address))

    # Find the instruction that finally executed: skip the DD/FD prefixes in front of it.
    address = case.Registers[11]
    while Initial(address) in (0xDD, 0xFD):
        address += 1
    address &= 0xFFFF
    if Initial(address) != 0xED:
        return
    opcode = Initial(address + 1)
    if opcode & 0xE4 != 0xA0:
        return

    kind = opcode & 3  # 0 load, 1 compare, 2 input, 3 output
    repeating = opcode >= 0xB0 and registers[11] == address
    flags = registers[0] & 0xFF

    if kind == 2:
        step = -1 if opcode & 8 else 1
        registers[12] = (case.Registers[1] + step) & 0xFFFF

    if repeating:
        flags = (flags & ~0x28) | ((address >> 8) & 0x28)
        if kind >= 2:
            b = registers[1] >> 8
            value = events[0][2]  # the byte read from / written to the port
            if flags & 0x01:
                flags &= ~0x10
                if value & 0x80:
                    if not EvenParity((b - 1) & 7):
                        flags ^= 0x04
                    if b & 0x0F == 0x00:
                        flags |= 0x10
                else:
                    if not EvenParity((b + 1) & 7):
                        flags ^= 0x04
                    if b & 0x0F == 0x0F:
                        flags |= 0x10
            elif not EvenParity(b & 7):
                flags ^= 0x04
        registers[0] = (registers[0] & 0xFF00) | flags


def InitialFlipFlops(case):
    return case.IFF1 | (case.IFF2 << 1) | (case.InterruptMode << 2) | (case.Halted << 4)


def EncodeEvents(events):
    out = bytearray([len(events)])
    for kind, address, value in events:
        out += struct.pack('<BHB', kind, address, value)
    return out


def EncodeDetailed(seed, opcode, case, result):
    registers, i, r, flipFlops, ticks, events = result
    mask = 0
    body = bytearray()
    for index in range(13):
        if registers[index] != case.Registers[index]:
            mask |= 1 << index
            body += struct.pack('<H', registers[index])
    body.append(r)
    if i != case.I or flipFlops != InitialFlipFlops(case):
        mask |= 1 << 13
        body += bytes([i, flipFlops])
    body.append(ticks)
    return struct.pack('<IBH', seed, opcode, mask) + body + EncodeEvents(events)


def EncodeCanonical(result):
    registers, i, r, flipFlops, ticks, events = result
    return struct.pack('<13H4B', *registers, i, r, flipFlops, ticks) + EncodeEvents(events)


def Fnv1a(data, value):
    for byte in data:
        value = ((value ^ byte) * 0x01000193) & MASK32
    return value


def GenerateGroup(oracle, group, opcodes, detailedCount, checksumCount, checksumBlocks):
    records = bytearray()
    caseCount = 0
    for opcode in opcodes:
        for index in range(detailedCount):
            seed = CaseSeed(group, opcode, index)
            case = MakeCase(seed, group, opcode)
            records += EncodeDetailed(seed, opcode, case, oracle.Run(case, group))
            caseCount += 1

        value = 0x811C9DC5
        for index in range(detailedCount, detailedCount + checksumCount):
            case = MakeCase(CaseSeed(group, opcode, index), group, opcode)
            value = Fnv1a(EncodeCanonical(oracle.Run(case, group)), value)
        checksumBlocks.append(struct.pack('<4B3I', group, opcode, 0, 0, detailedCount, checksumCount, value))

        if (group, opcode) in EXHAUSTIVE_AF:
            value = 0x811C9DC5
            for af in range(0x10000):
                case = MakeCase(CaseSeed(group, opcode, EXHAUSTIVE_INDEX_BASE + af), group, opcode)
                case.Registers[0] = af
                value = Fnv1a(EncodeCanonical(oracle.Run(case, group)), value)
            checksumBlocks.append(struct.pack('<4B3I', group, opcode, 1, 0, EXHAUSTIVE_INDEX_BASE, 0x10000, value))

    header = b'SSZ8' + struct.pack('<BBHI', 1, group, 0, caseCount)
    return header + records


# --- Disassembler reference listing -------------------------------------------------------------

def DisassemblyTemplates():
    """Documented instructions in the syntax DisassembleZ80 produces, located at $4000."""
    lines = []
    registers = ['b', 'c', 'd', 'e', 'h', 'l', 'a']
    memory = ['(hl)', '(ix+$05)', '(iy+$7f)', '(ix-$80)', '(iy-$01)']
    operands = registers + memory

    for target in registers:
        for source in operands + ['$5a']:
            lines.append(f'ld {target},{source}')
    for target in memory:
        for source in registers + ['$a5']:
            lines.append(f'ld {target},{source}')
    lines += ['ld a,(bc)', 'ld a,(de)', 'ld a,($1234)', 'ld (bc),a', 'ld (de),a', 'ld ($1234),a',
              'ld a,i', 'ld a,r', 'ld i,a', 'ld r,a']
    for pair in ['bc', 'de', 'hl', 'sp', 'ix', 'iy']:
        lines += [f'ld {pair},$beef', f'ld {pair},($c0de)', f'ld ($c0de),{pair}']
    lines += ['ld sp,hl', 'ld sp,ix', 'ld sp,iy']
    for pair in ['bc', 'de', 'hl', 'af', 'ix', 'iy']:
        lines += [f'push {pair}', f'pop {pair}']
    lines += ["ex af,af'", 'ex de,hl', 'exx', 'ex (sp),hl', 'ex (sp),ix', 'ex (sp),iy',
              'ldi', 'ldir', 'ldd', 'lddr', 'cpi', 'cpir', 'cpd', 'cpdr',
              'ini', 'inir', 'ind', 'indr', 'outi', 'otir', 'outd', 'otdr']

    for operation in ['add a,', 'adc a,', 'sub ', 'sbc a,', 'and ', 'xor ', 'or ', 'cp ']:
        for operand in operands + ['$0f']:
            lines.append(operation + operand)
    for operation in ['inc', 'dec']:
        for operand in operands + ['bc', 'de', 'hl', 'sp', 'ix', 'iy']:
            lines.append(f'{operation} {operand}')
    lines += ['daa', 'cpl', 'neg', 'ccf', 'scf', 'nop', 'halt', 'di', 'ei', 'im 0', 'im 1', 'im 2',
              'rlca', 'rla', 'rrca', 'rra', 'rld', 'rrd']
    for pair in ['bc', 'de', 'hl', 'sp']:
        lines += [f'add hl,{pair}', f'adc hl,{pair}', f'sbc hl,{pair}']
    lines += ['add ix,bc', 'add ix,de', 'add ix,ix', 'add ix,sp',
              'add iy,bc', 'add iy,de', 'add iy,iy', 'add iy,sp']

    for operation in ['rlc', 'rrc', 'rl', 'rr', 'sla', 'sra', 'srl']:
        for operand in operands:
            lines.append(f'{operation} {operand}')
    for operation in ['bit', 'res', 'set']:
        for bit in range(8):
            for operand in operands:
                lines.append(f'{operation} {bit},{operand}')

    conditions = ['nz', 'z', 'nc', 'c', 'po', 'pe', 'p', 'm']
    lines += ['jp $1234', 'jp (hl)', 'jp (ix)', 'jp (iy)', 'call $1234', 'ret', 'reti', 'retn']
    for condition in conditions:
        lines += [f'jp {condition},$1234', f'call {condition},$1234', f'ret {condition}']
    # Relative branches: the operand is the absolute target; the reach is -126..+129.
    for target in ['$4002', '$4000', '$3f82', '$4081']:
        lines += [f'jr {target}', f'djnz {target}']
        for condition in conditions[:4]:
            lines.append(f'jr {condition},{target}')
    for vector in range(0, 0x40, 8):
        lines.append(f'rst ${vector:02x}')

    lines += ['in a,($fe)', 'out ($fe),a']
    for register in registers:
        lines += [f'in {register},(c)', f'out (c),{register}']
    return lines


def GenerateDisassembly(assembler):
    out = []
    with tempfile.TemporaryDirectory() as directory:
        source = os.path.join(directory, 'line.asm')
        binary = os.path.join(directory, 'line.bin')
        for text in DisassemblyTemplates():
            with open(source, 'w') as file:
                file.write(f'\torg $4000\n\t{text}\n')
            subprocess.run([assembler, source, '-o', binary], check=True)
            with open(binary, 'rb') as file:
                out.append(f'{file.read().hex()}|{text}\n')
    return ''.join(out)


def Main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--output', default=os.path.join(root, 'Slapshot-Tests', 'data', 'Z80'))
    parser.add_argument('--no-disassembly', action='store_true',
                        help='do not regenerate Disassembly.txt (which needs z80asm)')
    arguments = parser.parse_args()
    os.makedirs(arguments.output, exist_ok=True)

    oracle = Oracle()
    checksumBlocks = []
    for group, name in enumerate(GROUP_NAMES):
        if group == GROUP_INTERRUPT:
            data = GenerateGroup(oracle, group, [0], DETAILED_INTERRUPT_CASES, CHECKSUM_INTERRUPT_CASES, checksumBlocks)
        else:
            data = GenerateGroup(oracle, group, range(256), DETAILED_CASES_PER_OPCODE, CHECKSUM_CASES_PER_OPCODE, checksumBlocks)
        with open(os.path.join(arguments.output, name + '.vec'), 'wb') as file:
            file.write(data)
        print(f'{name}.vec: {len(data)} bytes', file=sys.stderr)

    with open(os.path.join(arguments.output, 'Checksums.vec'), 'wb') as file:
        file.write(b'SSZC' + struct.pack('<BBHI', 1, 0, 0, len(checksumBlocks)) + b''.join(checksumBlocks))

    if not arguments.no_disassembly:
        assembler = shutil.which('z80asm')
        if assembler is None:
            sys.exit('z80asm not found; install it or pass --no-disassembly')
        with open(os.path.join(arguments.output, 'Disassembly.txt'), 'w') as file:
            file.write(GenerateDisassembly(assembler))


if __name__ == '__main__':
    Main()
