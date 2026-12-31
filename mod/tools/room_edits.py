# -*- coding: utf-8 -*-
r"""Dino Crisis ME setup: the mod's own edits of the game's rooms, put onto the rooms of the player's disc.

The package carries no room of the game. It carries room_edits.json (tools/make_room_edits.py writes it from the mod
author's Studio package): for a room - the hashes of the room blocks the edit is ready for (the disc the mod was made
on and the same room of every other disc we know, whose texts are longer or shorter) and, for each, the new block as
pieces: "C" a piece of the block on the disc, "A" bytes of the mod's own, "F" a run of one byte. Setup reads the room
from the player's disc, finds its room block among those hashes, builds the new block, checks its hash and packs the
room file exactly as the Studio does (dat.cpp lzss_encode, convert.cpp rebuild_container - byte for byte: on the disc
the mod was made on the result has the Studio's own SHA-1). A room whose block is none of them is left as it is on
the disc.

Next to a room go the two things the game reads from the Studio's package beside the room file: the list of the
Studio's new pieces (rooms/STxxx/script.txt - only the mod's own lines) and the polygons whose black is a colour
(opaque.txt; their corners are read from the player's disc here, the package has their hash).

  python room_edits.py apply <room_edits.json> <disc image> <out folder> [--files=<name, sector, bytes>.tsv]
  python room_edits.py selftest
"""
import hashlib
import json
import os
import struct
import subprocess
import sys

SECT = 2048
ROOM_DEST = 0x80100000
FORMAT = 'dc-room-edits-2'


# ---------------------------------------------------------------------------------------------- LZSS of the game

def lzss_decode(src, start, insize):
    """the game's unpacker (func_8002B138); a zero offset ends the stream (a translated disc pads with zero pairs)"""
    out = bytearray()
    pos = start
    end = start + insize
    ctrl = 0
    bits = 0
    while pos < end:
        if bits == 0:
            ctrl = src[pos]
            pos += 1
            bits = 8
            continue
        bit = ctrl & 1
        ctrl >>= 1
        bits -= 1
        if bit:
            if pos >= end:
                break
            out.append(src[pos])
            pos += 1
        else:
            if pos + 1 >= end:
                break
            lo = src[pos]
            hi = src[pos + 1]
            pos += 2
            off = ((hi & 0x0F) << 8) | lo
            ln = (hi >> 4) + 2
            if off == 0:
                break
            if off > len(out):
                return None
            if off >= ln:
                out += out[-off:len(out) - off + ln]
            else:
                for _ in range(ln):
                    out.append(out[-off])
    return bytes(out)


def lzss_encode(src):
    """The Studio's packer, byte for byte (dat.cpp lzss_encode). At every place: the longest match (2..17 bytes) that
    starts 1..4095 bytes back, of the equal ones the nearest. Then the parse of the least bits (a literal 9, a match 17;
    of the equal - a literal, then the shorter match)."""
    n = len(src)
    best_len = bytearray(n)
    best_off = [0] * n
    rfind = src.rfind
    prev = 0                                       # the match found at the place before
    for i in range(n - 1):
        lim = n - i
        if lim > 17:
            lim = 17
        lo = i - 4095
        if lo < 0:
            lo = 0
        low = prev - 1 if prev > 2 else 1          # the match of the place before, one byte shorter, is still there
        if low > lim:
            low = lim
        high = lim
        at = -1
        have = 0
        while low < high:
            mid = (low + high + 1) >> 1
            j = rfind(src[i:i + mid], lo, i - 1 + mid)
            if j >= 0:
                low = mid
                at = j
                have = mid
            else:
                high = mid - 1
        if low >= 2:
            if have != low:
                at = rfind(src[i:i + low], lo, i - 1 + low)
            if at >= 0:
                best_len[i] = low
                best_off[i] = i - at
                prev = low
                continue
        prev = 0
    cost = [0] * (n + 2)
    choice = bytearray(n + 1)
    for i in range(n - 1, -1, -1):
        c = 9 + cost[i + 1]
        ch = 1
        bl = best_len[i]
        if bl >= 2:
            seg = cost[i + 2:i + bl + 1]
            m = min(seg)
            if 17 + m < c:
                c = 17 + m
                ch = seg.index(m) + 2
        cost[i] = c
        choice[i] = ch
    out = bytearray()
    i = 0
    while i < n:
        cpos = len(out)
        out.append(0)
        ctrl = 0
        for b in range(8):
            if i >= n:
                break
            ln = choice[i]
            if ln <= 1:
                ctrl |= 1 << b
                out.append(src[i])
                i += 1
            else:
                off = best_off[i]
                out.append(off & 0xFF)
                out.append(((ln - 2) << 4) | ((off >> 8) & 0x0F))
                i += ln
        out[cpos] = ctrl
    return bytes(out)


def lzss_pad(src, best, min_size):
    """dat.cpp lzss_encode_min: not shorter than min_size - matches turned into literals, from the end"""
    if len(best) >= min_size:
        return best
    toks = []                                      # (literal, offset, length, place in src)
    pos = 0
    out = 0
    ctrl = 0
    bits = 0
    nb = len(best)
    while pos < nb:
        if bits == 0:
            ctrl = best[pos]
            pos += 1
            bits = 8
            continue
        bit = ctrl & 1
        ctrl >>= 1
        bits -= 1
        if bit:
            toks.append((True, 0, 1, out))
            pos += 1
            out += 1
        else:
            if pos + 1 >= nb:
                break
            lo = best[pos]
            hi = best[pos + 1]
            pos += 2
            ln = (hi >> 4) + 2
            toks.append((False, ((hi & 0x0F) << 8) | lo, ln, out))
            out += ln
    data = sum(1 if t[0] else 2 for t in toks)
    ntok = len(toks)
    expand = [False] * len(toks)
    i = len(toks)
    while i > 0 and data + (ntok + 7) // 8 < min_size:
        i -= 1
        if toks[i][0]:
            continue
        expand[i] = True
        data += toks[i][2] - 2
        ntok += toks[i][2] - 1
    res = bytearray()
    st = [0, 8, 0]                                 # place of the control byte, bits in it, the byte

    def put_bit(lit):
        if st[1] == 8:
            st[0] = len(res)
            res.append(0)
            st[2] = 0
            st[1] = 0
        if lit:
            st[2] |= 1 << st[1]
        st[1] += 1
        res[st[0]] = st[2]

    for k, t in enumerate(toks):
        if t[0]:
            put_bit(True)
            res.append(src[t[3]])
        elif expand[k]:
            for j in range(t[2]):
                put_bit(True)
                res.append(src[t[3] + j])
        else:
            put_bit(False)
            res.append(t[1] & 0xFF)
            res.append(((t[2] - 2) << 4) | ((t[1] >> 8) & 0x0F))
    return bytes(res)


# ---------------------------------------------------------------------------------------------- the room file

def parse_container(data):
    """[(type, size, dest, param, offset)] - the Studio's parse_container"""
    raw = []
    off = 0
    while off + 16 <= min(0x800, len(data)):
        t, sz, dest, param = struct.unpack_from('<4I', data, off)
        if t > 20 or sz == 0 or sz > len(data):
            break
        if t in (0, 7) and dest < 0x80000000:
            break
        raw.append((t, sz, dest, param))
        off += 16
    pos = 0x800
    out = []
    for (t, sz, dest, param) in raw:
        if pos + sz > len(data):
            break
        out.append((t, sz, dest, param, pos))
        pos = (pos + sz + SECT - 1) & ~(SECT - 1)
    return out


def room_block(data, ents):
    """(entry, its bytes unpacked): the one block that goes to 0x80100000 as memory (type 7 packed, type 0 plain)"""
    hits = [i for i, e in enumerate(ents) if e[0] in (0, 7) and e[2] == ROOM_DEST]
    if len(hits) != 1:
        return -1, None
    t, sz, dest, param, off = ents[hits[0]]
    return hits[0], (lzss_decode(data, off, sz) if t == 7 else data[off:off + sz])


def rebuild_container(orig, ents, entry, plain):
    """convert.cpp rebuild_container (the last block may grow): the room file with one block replaced; None - no room"""
    data = [orig[e[4]:e[4] + e[1]] for e in ents]
    sectors = (ents[entry][1] + SECT - 1) // SECT
    last = entry == len(ents) - 1
    if ents[entry][0] in (7, 8):
        enc = lzss_encode(plain)
        grown = len(enc) > sectors * SECT
        if grown and not last:
            return None
        if not grown and (len(enc) + SECT - 1) // SECT < sectors:
            enc = lzss_pad(plain, enc, (sectors - 1) * SECT + 1)
        if lzss_decode(enc, 0, len(enc)) != plain or (not grown and (len(enc) + SECT - 1) // SECT != sectors):
            return None
        data[entry] = enc
    else:
        need = (len(plain) + SECT - 1) // SECT
        if need != sectors and not (last and need > sectors):
            return None
        data[entry] = plain
    out = bytearray(orig[:0x800])
    out += bytes(0x800 - len(out))
    for i, d in enumerate(data):
        struct.pack_into('<I', out, i * 16 + 4, len(d))
    for d in data:
        out += d
        out += bytes((-len(out)) % SECT)
    return bytes(out)


# ---------------------------------------------------------------------------------------------- an edit

def sha1(b):
    return hashlib.sha1(b).hexdigest()


def masked(plain, vary):
    """the block with the places a disc may have of its own (its text) made zero"""
    b = bytearray(plain)
    for lo, hi in vary:
        b[lo:hi] = bytes(hi - lo)
    return bytes(b)


def apply_ops(base, ops):
    out = bytearray()
    for op in ops:
        if op[0] == 'C':
            if op[1] < 0 or op[1] + op[2] > len(base):
                return None
            out += base[op[1]:op[1] + op[2]]
        elif op[0] == 'A':
            out += bytes.fromhex(op[1])
        elif op[0] == 'F':
            out += bytes([op[1]]) * op[2]
        else:
            return None
    return bytes(out)


def fnv_xyz(vals):
    h = 2166136261
    for v in vals:
        for byte in struct.pack('<h', v):
            h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
    return h


def edit_room(spec, data):
    """(the new room file | None, how). A room has "bases": the room blocks the edit is ready for, each by its length
    and SHA-1 with the SHA-1 of the result - the first is the disc the mod was made on ('exact': the Studio's own
    block), the others are the same room of the other discs, with their own texts ('carried',
    tools/room_transplant.py). A block of no known disc: an edit that only changes bytes in place goes on when the
    block is the same up to the last changed byte ('by its start'). Else None and why."""
    ents = parse_container(data)
    k, plain = room_block(data, ents)
    if plain is None:
        return None, 'no room block in the file'
    h = sha1(plain)
    base = next((b for b in spec['bases'] if b['len'] == len(plain) and b['sha1'] == h), None)
    if base is not None:
        new_plain = apply_ops(plain, spec['ops'][base['ops']])
        if new_plain is None or len(new_plain) != base['out_len'] or sha1(new_plain) != base['out_sha1']:
            return None, 'the new block failed its check'
        how = 'exact' if base is spec['bases'][0] else 'carried'
    elif spec.get('inplace'):
        ip = spec['inplace']
        p = ip['prefix']
        if len(plain) < p or sha1(plain[:p]) != ip['prefix_sha1']:
            return None, 'another room block on this disc'
        b = bytearray(plain)
        for off, hx in ip['runs']:
            piece = bytes.fromhex(hx)
            b[off:off + len(piece)] = piece
        new_plain = bytes(b)
        how = 'by its start'
    else:
        return None, 'another room block on this disc'
    out = rebuild_container(data, ents, k, new_plain)
    if out is None:
        return None, 'the new block does not fit the room file'
    b0 = spec['bases'][0]
    if sha1(data) == b0['file_sha1'] and sha1(out) != b0['out_file_sha1']:
        return None, 'the new room file failed its check'
    return out, how


# ---------------------------------------------------------------------------------------------- setup's step

def disc_files(disc, files_tsv):
    """{NAME: (sector, bytes)} of the disc: its ISO directory, or the version's list"""
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, os.path.join(here, 'dc_extract'))
    from iso import list_files
    out = {}
    if files_tsv:
        for ln in open(files_tsv, encoding='utf-8'):
            p = ln.rstrip('\r\n').split('\t')
            if len(p) >= 3:
                out[p[0].rsplit('/', 1)[-1].upper()] = (int(p[1]), int(p[2]))
    else:
        for name, lba, size, isdir in list_files(disc):
            if not isdir:
                out[name.rsplit('/', 1)[-1].upper()] = (lba, size)
    return out


def run_parts(args, n):
    """28.12.2026: 114 rooms of the mod instead of 28, and most of the time is the packing of a room in Python - n copies of this
    script take the rooms in turn (--part=i/n); each says what it has done in its last line"""
    me = [sys.executable] + (['-I'] if sys.flags.isolated else []) + [os.path.abspath(__file__)]
    kw = {'creationflags': 0x08000000} if os.name == 'nt' else {}             # no windows of their own
    run = [subprocess.Popen(me + args + ['--part=%d/%d' % (i, n)], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, **kw) for i in range(n)]
    done, left, bad = [], [], []
    for p in run:
        out = p.communicate()[0].decode('utf-8', 'replace').strip().splitlines()
        if p.returncode != 0 or not out:
            bad.append('\n'.join(out[-8:]) or 'no output, exit code %d' % p.returncode)
            continue
        r = json.loads(out[-1])
        done += [tuple(x) for x in r['done']]
        left += [tuple(x) for x in r['left']]
    if bad:
        raise SystemExit('room_edits: ' + bad[0])
    return sorted(done), sorted(left)


def apply_all(edits_path, disc_path, out_dir, files_tsv=None, part=None, jobs=1):
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, os.path.join(here, 'dc_extract'))
    from iso import Disc
    edits = json.load(open(edits_path, encoding='utf-8'))
    if edits.get('format') != FORMAT:
        raise SystemExit('room_edits: not a %s file' % FORMAT)
    disc = Disc(disc_path)
    files = disc_files(disc, files_tsv)
    done = []
    left = []
    rooms = sorted(edits.get('rooms', {}))
    if jobs > 1 and part is None and len(rooms) > 8:
        done, left = run_parts(['apply', edits_path, disc_path, out_dir] + (['--files=' + files_tsv] if files_tsv else []), jobs)
        rooms = []
    if part is not None:
        rooms = rooms[part[0]::part[1]]
    for st in rooms:
        spec = edits['rooms'][st]
        hit = files.get(st + '.DAT')
        if not hit:
            left.append((st, 'no such file on this disc'))
            continue
        out, how = edit_room(spec, disc.read_bytes(hit[0], hit[1]))
        if out is None:
            left.append((st, how))
            continue
        os.makedirs(os.path.join(out_dir, 'rooms'), exist_ok=True)
        with open(os.path.join(out_dir, 'rooms', st + '.DAT'), 'wb') as f:
            f.write(out)
        keep = spec.get('keep') or []
        if keep:
            os.makedirs(os.path.join(out_dir, 'rooms', st), exist_ok=True)
            with open(os.path.join(out_dir, 'rooms', st, 'script.txt'), 'w', encoding='ascii', newline='\n') as f:
                f.write('; Dino Crisis ME: the pieces the mod puts into this room (its own lines of the room script)\n')
                f.write('\n'.join(keep) + '\n')
        done.append((st, how))
    if part is not None:
        print(json.dumps({'done': done, 'left': left}))
        return done, left
    # the polygons whose black is a colour: their corners from the player's disc, checked by the hash of the package
    lines = []
    marks_left = 0
    for st in sorted(edits.get('opaque', {})):
        hit = files.get(st + '.DAT')
        if not hit:
            continue
        data = disc.read_bytes(hit[0], hit[1])
        k, plain = room_block(data, parse_container(data))
        if plain is None:
            continue
        for rec, nv, want in edits['opaque'][st]:
            if rec + nv * 8 > len(plain):
                marks_left += 1
                continue
            xyz = []
            for c in range(nv):
                xyz += struct.unpack_from('<3h', plain, rec + c * 8)
            if fnv_xyz(xyz) != want:
                marks_left += 1
                continue
            lines.append('%s %X %d %s' % (st, rec, nv, ' '.join(str(v) for v in xyz)))
    if lines:
        os.makedirs(out_dir, exist_ok=True)
        with open(os.path.join(out_dir, 'opaque.txt'), 'w', encoding='ascii', newline='\n') as f:
            f.write('# Dino Crisis ME: polygons of the rooms whose black is a colour: room, record, corners, x y z of each\n')
            f.write('\n'.join(lines) + '\n')
    total = len(edits.get('rooms', {}))
    print('room edits: %d of %d rooms (%d as the mod was made, %d carried onto this disc\'s own texts, %d by the start of '
          'the block), %d marked polygons' % (
              len(done), total, sum(1 for d in done if d[1] == 'exact'), sum(1 for d in done if d[1] == 'carried'),
              sum(1 for d in done if d[1] == 'by its start'), len(lines)))
    if left:
        print('room edits: left as on the disc: ' + ', '.join('%s (%s)' % x for x in left))
    if marks_left:
        print('room edits: %d marked polygons are other on this disc - left' % marks_left)
    return done, left


def selftest():
    import random
    rnd = random.Random(5)
    for n in (0, 1, 2, 3, 17, 18, 100, 5000, 30000):
        src = bytes(rnd.choice(b'abc\x00\x00\x00\x01') for _ in range(n))
        enc = lzss_encode(src)
        assert lzss_decode(enc, 0, len(enc)) == src, n
        pad = lzss_pad(src, enc, len(enc) + 37)
        assert len(pad) >= min(len(enc) + 37, n + (n + 7) // 8), n      # all literals is the longest there is
        assert lzss_decode(pad, 0, len(pad)) == src, n
    print('room_edits selftest: ok')


def main(argv):
    if len(argv) >= 2 and argv[1] == 'selftest':
        selftest()
        return 0
    if len(argv) >= 5 and argv[1] == 'apply':
        files = next((a.split('=', 1)[1] for a in argv[5:] if a.startswith('--files=')), None)
        part = next((a.split('=', 1)[1] for a in argv[5:] if a.startswith('--part=')), None)
        apply_all(argv[2], argv[3], argv[4], files, tuple(int(x) for x in part.split('/')) if part else None,
                  max(1, min(8, os.cpu_count() or 1)))
        return 0
    sys.stderr.write(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
