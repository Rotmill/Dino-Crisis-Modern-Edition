# -*- coding: utf-8 -*-
r"""Dino Crisis ME setup: the ready data of the rooms (the light the author baked, the shade of the corners, what a room
shows and hides), put onto the rooms of the player's disc.

The package carries no geometry of the game. A light map of the Studio names the polygons of its room and has their
corners; in the package the corners are told only as the difference from the vertices of that polygon in the room block
(all zeros for a polygon that stands where its room has it). Setup reads the room from the player's disc and puts the
corners back, bit for bit. On another disc the texts of a room are longer or shorter, so a part of its geometry stands
at other addresses, and a few rooms have some polygons less than the USA v1.1 disc the author works on: static.json
(tools/make_static_data.py) knows for every room block of every disc we have where each group of polygons stands and
which polygon is which, and setup writes the addresses and numbers of this disc into the maps, the lamps and the bakes.

  python room_static.py apply <mod\roombake> <disc image> <stage> [--files=<name, sector, bytes>.tsv]

stage - the folder that becomes the pack: roomedit\rooms\STxxx.DAT of room_edits.py are read from it (the rooms with the
mod's edits), roombake\ and roomedit\rooms\stxxx\ are written into it. Standard library only.
"""
import hashlib
import json
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import room_edits as RE                                                # noqa: E402

FORMAT = 'dc-room-static-1'
BASE = 0x100000                                                        # the room block in the memory of the game, & 0x1FFFFF
ROW = 56                                                               # a polygon of a map: 12 floats, record, bits, half, live, 0
RAW = 55                                                               # ... its last byte in the package: 1 - the corners as they are (a
#                                                                        piece the author put in, whose record is not in the room block)
XYZ = struct.Struct('<3h2x3h2x3h2x3h')
F12 = struct.Struct('<12f')
HEX6 = re.compile(r'[0-9A-F]{6}')


# ---------------------------------------------------------------------------------------------- the room block

def groups(block):
    """[(address of its header, triangles, quads, CRC of the vertices)]: a group is its header (where its triangles are,
    where its quads are, how many of each), then the triangles, then the quads"""
    out = []
    n = len(block) & ~3
    w = struct.unpack('<%dI' % (n // 4), block[:n])
    end = n // 4 - 2
    top = 0x80000000 + BASE + 12
    i = 0
    while i < end:
        if w[i] == top + i * 4:
            nt = w[i + 2] & 0xFFFF
            nq = w[i + 2] >> 16
            size = 12 + nt * 40 + nq * 52
            if nt + nq and w[i + 1] == w[i] + nt * 40 and i * 4 + size <= n:
                out.append((BASE + i * 4, nt, nq, vertices_crc(block, i * 4 + 12, nt, nq)))
                i += size // 4
                continue
        i += 1
    return out


def vertices_crc(block, at, nt, nq):
    c = 0
    for k in range(nt):
        o = at + k * 40
        c = zlib.crc32(block[o:o + 6] + block[o + 8:o + 14] + block[o + 16:o + 22], c)
    at += nt * 40
    for k in range(nq):
        o = at + k * 52
        c = zlib.crc32(block[o:o + 6] + block[o + 8:o + 14] + block[o + 16:o + 22] + block[o + 24:o + 30], c)
    return c


class Moves(object):
    """where the polygons of the author's room stand on this disc. move - [from, to, by how much]; gone - [from, to]: a
    group this disc has not; poly - [group there, triangles, quads, group here, its signature, triangles here,
    [number here of each triangle], [... of each quad]] (-1 - this disc has no such polygon)"""

    def __init__(self, move=(), gone=(), poly=()):
        self.move = [tuple(m) for m in move]
        self.gone = [tuple(g) for g in gone]
        self.poly = {g[0]: g for g in poly}
        self.any = bool(self.move or self.gone or self.poly)
        self.less = bool(self.gone or any(-1 in g[6] or -1 in g[7] for g in poly))

    def of(self, a):
        for g in self.poly.values():
            if g[0] <= a < g[0] + 12 + g[1] * 40 + g[2] * 52:
                return g
        return None

    def group(self, gp):
        """the header of a group on this disc; None - no such group"""
        if gp in self.poly:
            return self.poly[gp][3]
        return self.at(gp)

    def number(self, gp, t, i):
        """(group, number) of a polygon on this disc; None - no such polygon"""
        g = self.poly.get(gp)
        if g is None:
            a = self.at(gp)
            return None if a is None else (a, i)
        n = g[6] if t == 't' else g[7]
        if not 0 <= i < len(n) or n[i] < 0:
            return None
        return g[3], n[i]

    def at(self, a):
        """the address of a polygon (or of a header) on this disc; None - this disc has not"""
        for lo, hi, d in self.move:
            if lo <= a < hi:
                return a + d
        for lo, hi in self.gone:
            if lo <= a < hi:
                return None
        g = self.of(a) if self.poly else None
        if g is None:
            return a
        o = a - g[0] - 12
        if o < 0:
            return g[3] + o + 12
        if o < g[1] * 40:
            k = g[6][o // 40]
            return None if k < 0 else g[3] + 12 + k * 40 + o % 40
        o -= g[1] * 40
        k = g[7][o // 52]
        return None if k < 0 else g[3] + 12 + g[5] * 40 + k * 52 + o % 52


# ---------------------------------------------------------------------------------------------- the polygons of a map

def corners(table, block, mv, out_rec):
    """the table of polygons with its corners XORed with the vertices of the room block: from the corners to the
    differences and back. out_rec - write the addresses of this disc"""
    n = len(table) // ROW
    mask = bytearray(len(table))
    out = bytearray(table)
    size = len(block)
    for i in range(n):
        at = i * ROW
        rec = int.from_bytes(table[at + 48:at + 52], 'little')
        if not rec or table[at + RAW]:
            continue
        a = (rec & 0x1FFFFF) if not mv.any else mv.at(rec & 0x1FFFFF)
        if a is None:                                                  # not on this disc: no corners, no record
            out[at:at + 52] = bytes(52)
            continue
        o = a - BASE
        if o < 0 or o + 40 > size:
            return None
        v = XYZ.unpack_from(block, o) if o + 32 <= size else None
        if v is None:
            return None
        if not table[at + 52] & 4:                                     # a triangle: its fourth corner is the third
            v = v[:9] + v[6:9]
        mask[at:at + 48] = F12.pack(*v)
        if out_rec and a != (rec & 0x1FFFFF):
            out[at + 48:at + 52] = struct.pack('<I', (rec & ~0x1FFFFF) | a)
    x = int.from_bytes(out, 'little') ^ int.from_bytes(mask, 'little')
    return bytearray(x.to_bytes(len(table), 'little'))


def studio(table):
    """the table as the Studio wrote it: without our marks"""
    for at in range(RAW, len(table), ROW):
        table[at] = 0
    return table


def corners_crc(table):
    c = 0
    for at in range(0, len(table), ROW):
        c = zlib.crc32(table[at:at + 48], c)
    return c


def packed(b):
    """(place of the header, place of the table, its length) of a packed map: "DCMAPK01", its first two parts as they are"""
    if len(b) < 84 or b[:8] != b'DCMAPK01':
        return None
    nr = struct.unpack_from('<I', b, 8)[0]
    if nr < 3 or nr > 4096:
        return None
    k0, _, _, _, r0, p0 = struct.unpack_from('<4I2Q', b, 20)
    k1, _, _, _, r1, p1 = struct.unpack_from('<4I2Q', b, 52)
    at = 20 + nr * 32
    if k0 or k1 or r0 != 96 or p0 != 96 or r1 != p1 or r1 % ROW or at + 96 + r1 > len(b):
        return None
    return at, at + 96, r1


def fill(b, block, mv, crc, lights_sha):
    """a packed map of the package -> the map for the player's disc; None - it is not of this room"""
    p = packed(b)
    if p is None:
        return None
    head, tab, n = p
    t = corners(b[tab:tab + n], block, mv, True)
    if t is None or (crc is not None and not mv.less and corners_crc(t) != crc):
        return None
    out = bytearray(b)
    out[tab:tab + n] = studio(t)
    if lights_sha is not None:                                         # the light is of this very list of lamps
        out[head + 36:head + 56] = lights_sha
    return bytes(out)


class Gone(Exception):
    pass


def readdress(b, mv):
    """a room bake or a list of lamps (JSON, bytes) with the addresses and the numbers of this disc: "gp" - a group by the
    place of its header (hex), with "t" and "i" - a polygon of it; "groups" and "layers" have groups for their names. What
    names a polygon this disc has not is left out"""
    if not mv.any:
        return b

    def walk(o):
        if isinstance(o, list):
            out = []
            for x in o:
                try:
                    out.append(walk(x))
                except Gone:
                    pass
            return out
        if not isinstance(o, dict):
            return o
        n = {}
        gp = o.get('gp')
        if isinstance(gp, str) and HEX6.fullmatch(gp):
            a = int(gp, 16)
            if isinstance(o.get('i'), int) and o.get('t') in ('t', 'q'):
                k = mv.number(a, o['t'], o['i'])
                if k is None:
                    raise Gone()
                n['gp'], n['i'] = '%06X' % k[0], k[1]
            else:
                k = mv.group(a)
                n['gp'] = gp if k is None else '%06X' % k
        for k, v in o.items():
            if k in n:
                continue
            if HEX6.fullmatch(k):
                a = int(k, 16)
                g = mv.poly.get(a)
                if g is not None and isinstance(v, dict) and 'sig' in v:
                    v = dict(v, sig=g[4])
                a = mv.group(a)
                if a is not None:
                    k = '%06X' % a
            n[k] = walk(v)
        return n
    return (json.dumps(walk(json.loads(b.decode('utf-8'))), indent=1, sort_keys=True, ensure_ascii=False) + '\n').encode('utf-8')


# ---------------------------------------------------------------------------------------------- setup's step

def moves_of(spec, block, probe):
    """(where the polygons stand, how): by the hash of the block, else the first set of moves the corners come out right with"""
    k = spec['discs'].get(hashlib.sha1(block).hexdigest())
    if k is not None:
        return Moves(**spec['sets'][k]), 'known'
    if probe is None:
        return Moves(), 'unknown'
    b, crc = probe
    head, tab, n = packed(b)
    for s in spec['sets']:
        mv = Moves(**s)
        if mv.less:
            continue
        t = corners(b[tab:tab + n], block, mv, False)
        if t is not None and corners_crc(t) == crc:
            return mv, 'found'
    return None, 'another room'


def read(p):
    with open(p, 'rb') as f:
        return f.read()


def write(p, b):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'wb') as f:
        f.write(b)


def room_files(src, st):
    """what the package has for a room: (name in the package, name in the pack)"""
    s = st.lower()
    d = os.path.join(src, 'rooms', s)
    if os.path.isfile(os.path.join(d, 'lights.json')):
        return [('rooms/%s/%s' % (s, n), 'roomedit/rooms/%s/%s' % (s, n)) for n in ('lights.json', 'light.dclm', 'shade.dcao')
                if os.path.isfile(os.path.join(d, n))]
    return [('lights/%s%s' % (s, e), 'roombake/lights/%s%s' % (s, e)) for e in ('.json', '.dclm', '.dcao')
            if os.path.isfile(os.path.join(src, 'lights', s + e))]


def room_apply(src, spec, maps, st, block, put):
    """one room: put(name in the pack, bytes). Returns how it went"""
    files = room_files(src, st)
    light = next(((a, read(os.path.join(src, *a.split('/')))) for a, b in files if a.endswith('.dclm')), None)
    mv, how = moves_of(spec, block, (light[1], maps[light[0]]['crc']) if light else None)
    bake = os.path.join(src, 'display', st + '.json')
    if mv is None:                                                     # a room we do not know: only what checks itself
        if os.path.isfile(bake):
            put('roombake/display/%s.json' % st.lower(), read(bake))
        return how
    if os.path.isfile(bake):
        b = read(bake)
        put('roombake/display/%s.json' % st.lower(), readdress(b, mv))
    sha = None
    out = []
    for a, b in files:
        d = light[1] if light and a == light[0] else read(os.path.join(src, *a.split('/')))
        if a.endswith('.json'):
            if mv.any:
                n = readdress(d, mv)
                if n != d:
                    sha = hashlib.sha1(n).digest()
                d = n
        else:
            d = fill(d, block, mv, maps[a]['crc'], sha if a.endswith('.dclm') else None)
            if d is None:
                return 'the corners do not fit'
        out.append((b, d))
    for b, d in out:
        put(b, d)
    return how


def rooms_of(disc_path, files_tsv, edited):
    """a reader of room blocks: the room with the mod's edits (setup made it a step before), else the disc's"""
    sys.path.insert(0, os.path.join(HERE, 'dc_extract'))
    from iso import Disc
    disc = Disc(disc_path)
    files = RE.disc_files(disc, files_tsv)

    def block(st):
        p = os.path.join(edited, st + '.DAT') if edited else ''
        if p and os.path.isfile(p):
            data = read(p)
        else:
            hit = files.get(st + '.DAT')
            if not hit:
                return None
            data = disc.read_bytes(hit[0], hit[1])
        return RE.room_block(data, RE.parse_container(data))[1]
    return block


def apply_all(src, disc_path, stage, files_tsv=None):
    spec = json.loads(read(os.path.join(src, 'static.json')).decode('utf-8'))
    if spec.get('format') != FORMAT:
        raise SystemExit('room_static: not a %s file' % FORMAT)
    block_of = rooms_of(disc_path, files_tsv, os.path.join(stage, 'roomedit', 'rooms'))
    left = []
    done = 0
    moved = 0

    def put(name, b):
        write(os.path.join(stage, *name.split('/')), b)
    for st in sorted(spec['rooms']):
        block = block_of(st)
        if block is None:
            left.append((st, 'no such room on this disc'))
            continue
        how = room_apply(src, spec['rooms'][st], spec['maps'], st, block, put)
        if how in ('known', 'found', 'unknown'):
            done += 1
            moved += spec['rooms'][st]['discs'].get(hashlib.sha1(block).hexdigest(), 0) != 0
        else:
            left.append((st, how))
    # what names no place of a room: the maps by the place of a polygon, the tone, the z-fight list, the common look
    for sub in ('ao', 'lamps', 'tint', 'zfight'):
        d = os.path.join(src, sub)
        for n in sorted(os.listdir(d)) if os.path.isdir(d) else []:
            put('roombake/%s/%s' % (sub, n.lower()), read(os.path.join(d, n)))
    b = os.path.join(src, 'lights', '_base.json')
    if os.path.isfile(b):
        put('roombake/lights/_base.json', read(b))
    print('rooms with their ready data: %d of %d (%d with a part of the room at other addresses)' % (done, len(spec['rooms']), moved))
    for st, why in left:
        print('left without it: %s - %s' % (st, why))
    return 0


def main(argv):
    files = None
    args = []
    for a in argv:
        if a.startswith('--files='):
            files = a[8:]
        else:
            args.append(a)
    if len(args) == 4 and args[0] == 'apply':
        return apply_all(args[1], args[2], args[3], files)
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
