"""Packs the game's data into one file that the build puts inside the program.

    python pack_data.py <stage folder> <out.pak>

17.09.2026, player: "keep dc_user.cfg, input.ini and SLUS_009.22 in data,
build everything else into the exe". Setup gathers what used to lie in data\
into a stage folder under the build tree - the startup settings and tuning
files, game.toml with the path to the disc image, the licence texts, the
camera collision and the rooms exported from the disc image - and this script
packs it. CMakeLists.txt links the pack into DinoCrisisME.exe as the resource
DCME_DATA; runtime/src/dc_pak.c reads it.

Every file under the stage folder goes in, named by its path relative to the
folder in lower case with '/' - the name the game used to open it by, relative
to the data folder - and sorted by that name (the order FindFirstFile gave).

Format, little-endian:
    "DCMEPAK1"  u32 count
    count times: u16 name_len, name bytes, 0, u32 offset, u32 size
    the files, each followed by a 0 byte (text can be read as a C string)

The pack is read back and compared with the stage folder before the script
reports success.
"""

import os
import struct
import sys

MAGIC = b"DCMEPAK1"

# Without these the game does not start the way it should: they are checked
# here, while setup can still say so, rather than as a black screen later.
REQUIRED = (
    "dc_env.cfg",
    "game.toml",
    "exported_rooms/library/manifest.txt",
    "exported_rooms/library/rooms_lba.txt",
)


def gather(stage):
    files = []
    for root, _dirs, names in os.walk(stage):
        for n in names:
            full = os.path.join(root, n)
            rel = os.path.relpath(full, stage).replace("\\", "/").lower()
            files.append((rel, full))
    files.sort(key=lambda t: t[0])
    return files


CHUNK = 1 << 22


def build(files, out):
    """writes the pack a piece at a time (28.12.2026: with the light of the rooms it is over 400 MB - never whole in the
    memory); returns its size"""
    names = [rel.encode("utf-8") for rel, _ in files]
    sizes = [os.path.getsize(full) for _, full in files]
    off = len(MAGIC) + 4 + sum(2 + len(nm) + 1 + 8 for nm in names)
    head = bytearray(MAGIC + struct.pack("<I", len(files)))
    for nm, size in zip(names, sizes):
        if len(nm) > 0xFFFF:
            sys.exit("name too long: %r" % nm)
        if off + size > 0x7FFFFFFF:
            sys.exit("pack too large")
        head += struct.pack("<H", len(nm)) + nm + b"\0" + struct.pack("<II", off, size)
        off += size + 1
    with open(out, "wb") as f:
        f.write(head)
        for (rel, full), size in zip(files, sizes):
            left = size
            with open(full, "rb") as src:
                while left:
                    d = src.read(min(left, CHUNK))
                    if not d:
                        sys.exit("shorter than it was: " + rel)
                    f.write(d)
                    left -= len(d)
            f.write(b"\0")
    return off


def check(out, files):
    with open(out, "rb") as f:
        if f.read(8) != MAGIC:
            return "magic"
        (count,) = struct.unpack("<I", f.read(4))
        if count != len(files):
            return "count %d != %d" % (count, len(files))
        where = []
        for rel, _full in files:
            (nl,) = struct.unpack("<H", f.read(2))
            name = f.read(nl + 1)[:-1].decode("utf-8")
            if name != rel:
                return "name %s != %s" % (name, rel)
            where.append(struct.unpack("<II", f.read(8)))
        for (rel, full), (off, size) in zip(files, where):
            f.seek(off)
            left = size
            with open(full, "rb") as src:
                while left:
                    n = min(left, CHUNK)
                    d = src.read(n)
                    if len(d) != n or f.read(n) != d:
                        return "data of " + rel
                    left -= n
                if src.read(1) or f.read(1) != b"\0":
                    return "data of " + rel
    return None


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    stage, out = sys.argv[1], sys.argv[2]
    if not os.path.isdir(stage):
        sys.exit("no stage folder: " + stage)
    files = gather(stage)
    have = {rel for rel, _ in files}
    missing = [r for r in REQUIRED if r not in have]
    if missing:
        sys.exit("missing from the stage folder: " + ", ".join(missing))
    rooms = sum(1 for r in have if r.startswith("exported_rooms/library/room_") and r.endswith(".dcroom"))
    coll = sum(1 for r in have if r.startswith("exported_rooms/collision/") and r.endswith(".obj"))
    size = build(files, out)
    bad = check(out, files)
    if bad:
        sys.exit("pack does not read back: " + bad)
    print("dcme_data.pak: %d files, %d bytes (rooms %d, collision %d)" % (len(files), size, rooms, coll))


if __name__ == "__main__":
    main()
