"""Writes a window of a PS-X EXE for the recompiler: the same header with the window's text address and size, and the
window's bytes.

    python exe_view.py <exe> <out exe> <lo> <hi>          (hex addresses, hi not included)

02.12.2026 (the Polish fan translation, made on USA v1.1): the recompiler decodes everything from a function start up
to the next start as code. The translation's subtitle code sits right in front of 22 KB of its packed text, subtitles
and tables; read as code, those bytes gave false branch targets, and the recompiler cut real functions of the game at
them (some between a branch and its delay slot). Setup gives the recompiler only the program's code (version.txt:
recomp_range); the game still loads the whole exe.
"""
import struct
import sys


def die(msg):
    sys.exit("exe_view: " + msg)


def view(d, lo, hi):
    """the window lo..hi of the exe d (bytes), or SystemExit"""
    if len(d) < 0x800 or d[:8] != b"PS-X EXE":
        die("not a PS-X EXE")
    pc0, t_addr, t_size = struct.unpack_from("<I", d, 0x10)[0], *struct.unpack_from("<II", d, 0x18)
    if len(d) < 0x800 + t_size:
        die("the exe is shorter than its header says")
    if not (t_addr <= lo < hi <= t_addr + t_size and lo % 4 == 0 and hi % 4 == 0):
        die("the window 0x%08X..0x%08X is not inside the exe's 0x%08X..0x%08X" % (lo, hi, t_addr, t_addr + t_size))
    if not lo <= pc0 < hi:
        die("the entry 0x%08X is outside the window" % pc0)
    hdr = bytearray(d[:0x800])
    struct.pack_into("<II", hdr, 0x18, lo, hi - lo)
    return bytes(hdr) + d[0x800 + lo - t_addr:0x800 + hi - t_addr]


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    try:
        lo, hi = int(sys.argv[3], 16), int(sys.argv[4], 16)
    except ValueError:
        die("the window's addresses are hex numbers")
    d = open(sys.argv[1], "rb").read()
    out = view(d, lo, hi)
    open(sys.argv[2], "wb").write(out)
    print("window 0x%08X..0x%08X (entry 0x%08X): %d bytes -> %s"
          % (lo, hi, struct.unpack_from("<I", out, 0x10)[0], len(out), sys.argv[2]))


if __name__ == "__main__":
    main()
