"""Unpacks a PS-X EXE that a fan translation packed, as its stub itself does on the console.

    python unpack_exe.py <packed exe> <out exe> [lzss|stub_run|gather_widen]      (lzss by default)

26.10.2026 (the Arabic translation of the Japanese disc, SLPS_021.80): the exe is a stub at its text address that unpacks
the program into lower RAM, calls FlushCache and jumps to the program's entry. The recompiler needs the program itself,
so setup unpacks it here and checks the result by its sha256 (version.txt: exe_unpacked_sha256).

The stub must be word for word the known one (only the three addresses and the entry may differ), else nothing is
written. The loop: a flag byte, low bit first, with a 0x100 sentinel; bit 1 - one literal byte, bit 0 - a pair b0 b1:
distance b0 | (b1 & 15) << 8 back from the output, (b1 >> 4) + 2 bytes copied one by one. The stub stops when the
output reaches the end address exactly.

The out exe: the header of the packed one with pc0 = the entry, t_addr = the output address, t_size = the output size
rounded up to 2 KB, then the program (zeros after it to that size).

stub_run (15.11.2026, the Brazilian Portuguese fan translation v1.3 by Lion-Man, Master_Luc and ajkmetiuk): the exe on the
disc is the translators' intro with the game packed behind it. At its text address 0x80100000 is the unpacker: a0 = its
data (0x801005C0), a1 = 0x8000F800, and it writes a whole PS-X EXE there - the header at 0x8000F800, the program from the
header's text address. Its format is not decoded here: the unpacker runs as it is in a small MIPS R3000 interpreter (no
load delay, no coprocessors - it uses none), only when its code is byte for byte the known one (RUN_SHA256). The out exe
is that header and the program, as the BIOS would load it.

gather_widen (02.12.2026, the Polish fan translation 0.9.0-beta.1 by RetroFajne.pl, made on USA v1.1): the program stays
where it is. The exe's entry is a stub after the game's code: it gathers the translated text from pieces of the exe (a
table of source and length pairs up to a zero source; every byte is zeroed at its source after the copy) into one
buffer, widens every byte of a range to the 16-bit character code of the game's font at a lower address (b < 0xFE:
0x8000 | b << 1, 0xFE: 0xC000, 0xFF: 0xA000) and jumps to the game's entry. The stub must be word for word the known one
(only its addresses and the entry may differ); it runs here in its own order of reads and writes. The out exe: the
header with pc0 = the entry and the text from the lowest address the stub writes (whole 2 KB below the exe's) to the
exe's end, as the stub leaves the memory.
"""
import hashlib
import struct
import sys

# the stub, 49 words from its text address: (word, mask) - the bits of the mask may differ
_ADDR = 0x0000FFFF          # lui/ori of the source, output and end addresses: their immediates
_JUMP = 0x03FFFFFF          # j <entry>: its target
STUB = [
    (0x3C080000, _ADDR), (0x35080000, _ADDR), (0x3C090000, _ADDR), (0x35290000, _ADDR), (0x3C0A0000, _ADDR),
    (0x354A0000, _ADDR), (0x240B0000, 0), (0x112A0024, 0), (0x00000000, 0), (0x2D6C0002, 0), (0x11800005, 0),
    (0x00000000, 0), (0x910B0000, 0), (0x00000000, 0), (0x356B0100, 0), (0x25080001, 0), (0x316C0001, 0),
    (0x000B5842, 0), (0x11800007, 0), (0x00000000, 0), (0x910C0000, 0), (0x25080001, 0), (0xA12C0000, 0),
    (0x25290001, 0), (0x1000FFEE, 0), (0x00000000, 0), (0x910C0000, 0), (0x910D0001, 0), (0x25080002, 0),
    (0x31AE000F, 0), (0x000E7200, 0), (0x01CC7025, 0), (0x012E7023, 0), (0x000D6902, 0), (0x25AD0002, 0),
    (0x91CC0000, 0), (0x25CE0001, 0), (0xA12C0000, 0), (0x25290001, 0), (0x25ADFFFF, 0), (0x15A0FFFA, 0),
    (0x00000000, 0), (0x1000FFDC, 0), (0x00000000, 0), (0x24090044, 0), (0x0C000028, 0), (0x00000000, 0),
    (0x08000000, _JUMP), (0x00000000, 0),
]


def die(msg):
    sys.exit("unpack_exe: " + msg)


def unpack(d):
    """the unpacked exe of a packed one (bytes), or SystemExit"""
    if len(d) < 0x800 + 4 * len(STUB) or d[:8] != b"PS-X EXE":
        die("not a PS-X EXE")
    pc0, t_addr, t_size = struct.unpack_from("<I", d, 0x10)[0], *struct.unpack_from("<II", d, 0x18)
    if pc0 != t_addr or len(d) < 0x800 + t_size:
        die("the entry is not a stub at the text address")

    def word(a):
        o = 0x800 + a - t_addr
        if not 0x800 <= o <= len(d) - 4:
            die("address 0x%08X outside the exe" % a)
        return struct.unpack_from("<I", d, o)[0]

    for k, (w, mask) in enumerate(STUB):
        if word(t_addr + 4 * k) & ~mask & 0xFFFFFFFF != w & ~mask & 0xFFFFFFFF:
            die("not the known LZSS stub (word %d)" % k)

    def lui_ori(a):
        return ((word(a) & 0xFFFF) << 16) | (word(a + 4) & 0xFFFF)
    src, dst, end = lui_ori(t_addr), lui_ori(t_addr + 8), lui_ori(t_addr + 16)
    entry = (t_addr & 0xF0000000) | ((word(t_addr + 4 * 47) & 0x03FFFFFF) << 2)
    if not (0x80010000 <= dst < end <= 0x80200000 and dst <= entry < end):
        die("addresses out of range: output 0x%08X..0x%08X, entry 0x%08X" % (dst, end, entry))
    si = 0x800 + src - t_addr
    stop = 0x800 + t_size
    out = bytearray()
    flags = 0
    n = end - dst
    while len(out) != n:
        if len(out) > n:
            die("the output runs past the end address")
        if flags < 2:
            if si >= stop:
                die("the packed data runs out")
            flags = d[si] | 0x100
            si += 1
        bit, flags = flags & 1, flags >> 1
        if bit:
            if si >= stop:
                die("the packed data runs out")
            out.append(d[si])
            si += 1
        else:
            if si + 1 >= stop:
                die("the packed data runs out")
            b0, b1 = d[si], d[si + 1]
            si += 2
            dist = b0 | ((b1 & 15) << 8)
            if dist == 0 or dist > len(out):
                die("a pair reaches before the output")
            for _ in range((b1 >> 4) + 2):
                out.append(out[len(out) - dist])
    size = (n + 0x7FF) & ~0x7FF
    hdr = bytearray(d[:0x800])
    struct.pack_into("<I", hdr, 0x10, entry)
    struct.pack_into("<II", hdr, 0x18, dst, size)
    return bytes(hdr) + bytes(out) + bytes(size - n), (src, dst, end, entry)


RUN_LO, RUN_HI = 0x80100000, 0x801005C0          # the unpacker's code; its packed data follow it
RUN_SHA256 = "8059ac5e3b9bb1bd9f6bc05f7bc199d050eef9cb460014cc56a40a5b28ceb7bb"
RUN_HDR = 0x8000F800                             # where it writes the PS-X EXE header
RUN_RET = 0xDEAD0000                             # the return address it is given: its last jr ra ends the run
RUN_STEPS = 200000000                            # the PT-BR exe takes 24 million


def unpack_run(d):
    """the unpacked exe of a stub_run one (bytes), or SystemExit"""
    if len(d) < 0x800 or d[:8] != b"PS-X EXE":
        die("not a PS-X EXE")
    gp0, t_addr, t_size = struct.unpack_from("<III", d, 0x14)
    if t_addr != RUN_LO or t_size < RUN_HI - RUN_LO or len(d) < 0x800 + t_size or (t_addr & 0x1FFFFF) + t_size > 0x200000:
        die("the unpacker is not at the text address")
    if hashlib.sha256(d[0x800:0x800 + RUN_HI - RUN_LO]).hexdigest() != RUN_SHA256:
        die("not the known unpacker")
    ram = bytearray(0x200000)
    ram[t_addr & 0x1FFFFF:(t_addr & 0x1FFFFF) + t_size] = d[0x800:0x800 + t_size]
    M = 0xFFFFFFFF
    r = [0] * 32
    r[28], r[29], r[31] = gp0, 0x801FFF00, RUN_RET
    pc, npc, steps = RUN_LO, RUN_LO + 4, 0
    unpack_w, unpack_h, unpack_sh = struct.Struct("<I").unpack_from, struct.Struct("<H").unpack_from, struct.Struct("<h").unpack_from
    pack_w, pack_h = struct.Struct("<I").pack_into, struct.Struct("<H").pack_into

    def s16(v):
        return v - 0x10000 if v & 0x8000 else v

    def s32(v):
        return v - 0x100000000 if v & 0x80000000 else v

    def addr(a):
        a &= M
        if (a & 0x1FFFFFFF) >= 0x200000:
            die("the unpacker touched 0x%08X, outside RAM" % a)
        return a & 0x1FFFFF

    while RUN_LO <= pc < RUN_HI:
        steps += 1
        if steps > RUN_STEPS:
            die("the unpacker did not end in %d steps" % RUN_STEPS)
        w = unpack_w(ram, pc & 0x1FFFFF)[0]
        cur = pc
        pc = npc
        npc = pc + 4
        op = w >> 26
        rs = (w >> 21) & 31
        rt = (w >> 16) & 31
        imm = w & 0xFFFF
        if op == 0:
            f = w & 63
            rd = (w >> 11) & 31
            sa = (w >> 6) & 31
            if f == 0: v = (r[rt] << sa) & M
            elif f == 2: v = r[rt] >> sa
            elif f == 3: v = (s32(r[rt]) >> sa) & M
            elif f == 4: v = (r[rt] << (r[rs] & 31)) & M
            elif f == 6: v = r[rt] >> (r[rs] & 31)
            elif f == 7: v = (s32(r[rt]) >> (r[rs] & 31)) & M
            elif f == 8:
                npc = r[rs]
                continue
            elif f == 9:
                t = r[rs]
                if rd: r[rd] = (cur + 8) & M
                npc = t
                continue
            elif f in (32, 33): v = (r[rs] + r[rt]) & M
            elif f in (34, 35): v = (r[rs] - r[rt]) & M
            elif f == 36: v = r[rs] & r[rt]
            elif f == 37: v = r[rs] | r[rt]
            elif f == 38: v = r[rs] ^ r[rt]
            elif f == 39: v = ~(r[rs] | r[rt]) & M
            elif f == 42: v = 1 if s32(r[rs]) < s32(r[rt]) else 0
            elif f == 43: v = 1 if r[rs] < r[rt] else 0
            else: die("the unpacker has an unknown instruction %08X at 0x%08X" % (w, cur))
            if rd: r[rd] = v
            continue
        if op == 2 or op == 3:
            if op == 3: r[31] = (cur + 8) & M
            npc = (pc & 0xF0000000) | ((w & 0x03FFFFFF) << 2)
            continue
        if 4 <= op <= 7 or op == 1:
            if op == 4: c = r[rs] == r[rt]
            elif op == 5: c = r[rs] != r[rt]
            elif op == 6: c = s32(r[rs]) <= 0
            elif op == 7: c = s32(r[rs]) > 0
            else:
                if rt not in (0, 1, 16, 17):
                    die("the unpacker has an unknown instruction %08X at 0x%08X" % (w, cur))
                c = s32(r[rs]) < 0 if rt in (0, 16) else s32(r[rs]) >= 0
                if rt in (16, 17): r[31] = (cur + 8) & M
            if c: npc = (pc + s16(imm) * 4) & M
            continue
        if op == 15:
            if rt: r[rt] = imm << 16
            continue
        if 8 <= op <= 14:
            if op in (8, 9): v = (r[rs] + s16(imm)) & M
            elif op == 10: v = 1 if s32(r[rs]) < s16(imm) else 0
            elif op == 11: v = 1 if r[rs] < (s16(imm) & M) else 0
            elif op == 12: v = r[rs] & imm
            elif op == 13: v = r[rs] | imm
            else: v = r[rs] ^ imm
            if rt: r[rt] = v
            continue
        a = addr(r[rs] + s16(imm))
        if op == 32: v = ram[a]; v = (v - 256) & M if v & 128 else v
        elif op == 36: v = ram[a]
        elif op == 33: v = unpack_sh(ram, a)[0] & M
        elif op == 37: v = unpack_h(ram, a)[0]
        elif op == 35: v = unpack_w(ram, a)[0]
        elif op == 40:
            ram[a] = r[rt] & 255
            continue
        elif op == 41:
            pack_h(ram, a, r[rt] & 0xFFFF)
            continue
        elif op == 43:
            pack_w(ram, a, r[rt])
            continue
        else: die("the unpacker has an unknown instruction %08X at 0x%08X" % (w, cur))
        if rt: r[rt] = v
    if pc != RUN_RET:
        die("the unpacker left its code for 0x%08X" % pc)
    h = bytes(ram[RUN_HDR & 0x1FFFFF:(RUN_HDR & 0x1FFFFF) + 0x800])
    if h[:8] != b"PS-X EXE":
        die("no PS-X EXE header after the unpacker")
    entry, dst, size = struct.unpack_from("<I", h, 0x10)[0], *struct.unpack_from("<II", h, 0x18)
    if not (0x80010000 <= dst and (dst & 0x1FFFFF) + size <= 0x200000 and dst <= entry < dst + size and size % 0x800 == 0):
        die("the unpacked header is out of range: 0x%08X, %d bytes, entry 0x%08X" % (dst, size, entry))
    print("stub_run: %d steps" % steps)
    return h + bytes(ram[dst & 0x1FFFFF:(dst & 0x1FFFFF) + size]), (RUN_HI, dst, dst + size, entry)


# gather_widen: the stub, 40 words from the exe's entry: (word, mask)
GW_STUB = [
    (0x3C0E0000, _ADDR), (0x35CE0000, _ADDR), (0x3C090000, _ADDR), (0x35290000, _ADDR), (0x8DC80000, 0),
    (0x8DCA0004, 0), (0x1100000B, 0), (0x25CE0008, 0), (0x910B0000, 0), (0xA1000000, 0), (0xA12B0000, 0),
    (0x25290001, 0), (0x254AFFFF, 0), (0x1540FFFA, 0), (0x25080001, 0), (0x1000FFF4, 0), (0x00000000, 0),
    (0x00000000, 0), (0x3C080000, _ADDR), (0x35080000, _ADDR), (0x3C090000, _ADDR), (0x35290000, _ADDR),
    (0x3C0A0000, _ADDR), (0x354A0000, _ADDR), (0x910B0000, 0), (0x25080001, 0), (0x2D6C00FE, 0), (0x15800006, 0),
    (0x000B6040, 0), (0x316C0001, 0), (0x11800004, 0), (0x340CC000, 0), (0x10000002, 0), (0x340CA000, 0),
    (0x358C8000, 0), (0xA52C0000, 0), (0x150AFFF3, 0), (0x25290002, 0), (0x08000000, _JUMP), (0x00000000, 0),
]


def unpack_gather(d):
    """the unpacked exe of a gather_widen one (bytes), or SystemExit"""
    if len(d) < 0x800 or d[:8] != b"PS-X EXE":
        die("not a PS-X EXE")
    pc0, t_addr, t_size = struct.unpack_from("<I", d, 0x10)[0], *struct.unpack_from("<II", d, 0x18)
    top = t_addr + t_size
    if len(d) < 0x800 + t_size or not 0x80010000 <= t_addr < top <= 0x80200000:
        die("the exe does not fit in RAM")
    if not t_addr <= pc0 <= top - 4 * len(GW_STUB):
        die("the entry is not in the exe")
    ram = bytearray(0x200000)
    ram[t_addr & 0x1FFFFF:(t_addr & 0x1FFFFF) + t_size] = d[0x800:0x800 + t_size]

    def at(a, n=1):
        """the RAM offset of n bytes at a, or SystemExit"""
        if not 0x80010000 <= a <= 0x80200000 - n:
            die("address 0x%08X outside RAM" % a)
        return a & 0x1FFFFF

    def word(a):
        return struct.unpack_from("<I", ram, at(a, 4))[0]

    for k, (w, mask) in enumerate(GW_STUB):
        if word(pc0 + 4 * k) & ~mask & 0xFFFFFFFF != w & ~mask & 0xFFFFFFFF:
            die("not the known gather and widen stub (word %d)" % k)

    def lui_ori(a):
        return ((word(a) & 0xFFFF) << 16) | (word(a + 4) & 0xFFFF)
    table, buf = lui_ori(pc0), lui_ori(pc0 + 8)
    src, dst, end = lui_ori(pc0 + 72), lui_ori(pc0 + 80), lui_ori(pc0 + 88)
    entry = ((pc0 + 156) & 0xF0000000) | ((word(pc0 + 152) & 0x03FFFFFF) << 2)
    lo, hi = t_addr, top                    # the out exe: the exe and all the stub writes
    # the gather: each byte of a piece goes to the buffer, then is zeroed at its source (in the stub's order)
    t6, t1 = table, buf
    while True:
        s, n = word(t6), word(t6 + 4)
        t6 += 8
        if s == 0:
            break
        if not 0 < n <= 0x200000:
            die("a piece of 0x%X bytes at 0x%08X" % (n, s))
        si, oi = at(s, n), at(t1, n)
        for i in range(n):
            b = ram[si + i]
            ram[si + i] = 0
            ram[oi + i] = b
        lo, hi = min(lo, t1), max(hi, t1 + n)
        t1 += n
    # the widening: a byte is read before its code is written (the output may run over the input behind it)
    if not src < end or dst & 1:
        die("widening 0x%08X..0x%08X to 0x%08X" % (src, end, dst))
    si, oi = at(src, end - src), at(dst, 2 * (end - src))
    for i in range(end - src):
        b = ram[si + i]
        struct.pack_into("<H", ram, oi + 2 * i, 0x8000 | b << 1 if b < 0xFE else (0xA000 if b & 1 else 0xC000))
    lo, hi = min(lo, dst), max(hi, dst + 2 * (end - src))
    lo = t_addr - ((t_addr - lo + 0x7FF) & ~0x7FF)
    hi = lo + ((hi - lo + 0x7FF) & ~0x7FF)
    if not (0x80010000 <= lo and hi <= 0x80200000 and lo <= entry < hi):
        die("the unpacked range is out of RAM: 0x%08X..0x%08X, entry 0x%08X" % (lo, hi, entry))
    hdr = bytearray(d[:0x800])
    struct.pack_into("<I", hdr, 0x10, entry)
    struct.pack_into("<II", hdr, 0x18, lo, hi - lo)
    print("gather_widen: text 0x%08X..0x%08X from the table at 0x%08X" % (dst, dst + 2 * (end - src), table))
    return bytes(hdr) + bytes(ram[lo & 0x1FFFFF:(lo & 0x1FFFFF) + (hi - lo)]), (table, lo, hi, entry)


METHODS = {"lzss": unpack, "stub_run": unpack_run, "gather_widen": unpack_gather}


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    method = sys.argv[3].lower() if len(sys.argv) > 3 else "lzss"
    if method not in METHODS:
        die("unknown method: " + method)
    d = open(sys.argv[1], "rb").read()
    exe, (src, dst, end, entry) = METHODS[method](d)
    open(sys.argv[2], "wb").write(exe)
    print("unpacked 0x%08X..0x%08X (entry 0x%08X): %d bytes -> %s" % (dst, end, entry, len(exe), sys.argv[2]))


if __name__ == "__main__":
    main()
