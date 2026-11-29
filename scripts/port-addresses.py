"""Find where code and data at known addresses of one SSX 3 default.xbe are in another release.

    py -3 scripts/port-addresses.py <from default.xbe> <to default.xbe> <address>[:<bytes>] ...

For each address it disassembles <bytes> (default 96) of code there, replaces every absolute
address in the image and every branch or call that leaves that window with a wildcard, and looks
for that pattern in the other XBE. One match is the address in the other release; none or several
are reported as such. With --data <code address>:<data address> it also reads, at the matched code,
which data address the same instruction uses (for globals such as D3D's device pointer).
Needs capstone (pip install capstone), as the build already does.
"""
import re
import struct
import sys

import capstone
from capstone import x86


class Xbe:
    def __init__(self, path):
        self.raw = open(path, "rb").read()
        self.base, = struct.unpack_from("<I", self.raw, 0x104)
        self.size, = struct.unpack_from("<I", self.raw, 0x10C)
        count, headers = struct.unpack_from("<II", self.raw, 0x11C)
        self.sections = []  # (va, vsize, raw offset, raw size)
        for i in range(count):
            _, va, vsize, raw, rsize = struct.unpack_from("<IIIII", self.raw, headers - self.base + 56 * i)
            self.sections.append((va, vsize, raw, rsize))

    def read(self, va, n):
        for sva, vsize, raw, rsize in self.sections:
            if sva <= va < sva + rsize:
                return self.raw[raw + va - sva: raw + min(rsize, va - sva + n)]
        raise SystemExit("0x%08X is not in the file's sections" % va)

    def image(self):
        """Every section's bytes and where they are: (va, bytes)."""
        return [(va, self.raw[raw:raw + rsize]) for va, _, raw, rsize in self.sections]

    def in_image(self, v):
        return self.base <= v < self.base + self.size


cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
cs.detail = True


def pattern(xbe, start, length):
    """The code at start as a byte regex, image addresses and outside branches as wildcards, and
    the instructions (to read data operands at the match)."""
    code = xbe.read(start, length)
    parts, insns = [], []
    for ins in cs.disasm(code, start):
        b = bytearray(ins.bytes)
        wild = [False] * len(b)
        for op in ins.operands:
            if op.type == x86.X86_OP_IMM:
                v = op.imm & 0xFFFFFFFF
                relative = ins.group(capstone.CS_GRP_JUMP) or ins.group(capstone.CS_GRP_CALL)
                if relative:
                    if not (start <= v < start + length):
                        size = 4 if ins.size >= 5 else 1  # rel32, or rel8 (short jumps)
                        for k in range(ins.size - size, ins.size):
                            wild[k] = True
                elif xbe.in_image(v) and ins.imm_size == 4:
                    for k in range(ins.imm_offset, ins.imm_offset + 4):
                        wild[k] = True
            elif op.type == x86.X86_OP_MEM and ins.disp_size == 4 and xbe.in_image(op.mem.disp & 0xFFFFFFFF):
                for k in range(ins.disp_offset, ins.disp_offset + 4):
                    wild[k] = True
        for k, byte in enumerate(b):
            parts.append(b"." if wild[k] else re.escape(bytes([byte])))
        insns.append(ins)
        if ins.address + ins.size >= start + length:
            break
    return b"".join(parts), insns


def find(src, dst, start, length):
    rx, insns = pattern(src, start, length)
    rx = re.compile(rx, re.S)
    hits = []
    for va, data in dst.image():
        for m in rx.finditer(data):
            hits.append(va + m.start())
    return hits, insns


def data_operand(xbe, ins_va):
    """The image address the instruction at ins_va reads or writes (its disp32 or imm32)."""
    ins = next(cs.disasm(xbe.read(ins_va, 16), ins_va))
    for op in ins.operands:
        if op.type == x86.X86_OP_MEM and xbe.in_image(op.mem.disp & 0xFFFFFFFF):
            return op.mem.disp & 0xFFFFFFFF
        if op.type == x86.X86_OP_IMM and xbe.in_image(op.imm & 0xFFFFFFFF):
            return op.imm & 0xFFFFFFFF
    return None


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    src, dst = Xbe(argv[0]), Xbe(argv[1])
    for spec in argv[2:]:
        want_data = spec.startswith("data=")
        if want_data:
            # data=<code va that uses it>:<data va>: the data address at the matched code
            code_va, data_va = (int(x, 16) for x in spec[5:].split(":"))
            # the function the instruction is in is unknown: match 48 bytes from 24 before it
            lo = code_va - 24
            hits, _ = find(src, dst, lo, 48)
            if len(hits) != 1:
                print("data 0x%08X (used at 0x%08X): %d matches" % (data_va, code_va, len(hits)))
                continue
            got = data_operand(dst, hits[0] + 24)
            print("data 0x%08X -> 0x%08X   (used at 0x%08X -> 0x%08X)" % (data_va, got or 0, code_va, hits[0] + 24))
            continue
        va, _, n = spec.partition(":")
        va, n = int(va, 16), int(n or "96")
        hits, insns = find(src, dst, va, n)
        print("0x%08X -> %s   (%d instructions, %d bytes)" % (
            va, ", ".join("0x%08X" % h for h in hits) or "no match", len(insns), sum(i.size for i in insns)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
