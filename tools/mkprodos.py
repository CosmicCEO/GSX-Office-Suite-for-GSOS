#!/usr/bin/env python3
"""Build a ProDOS-format volume image (usable by GS/OS) from a manifest, reproducibly.

  mkprodos.py --volume GSX.OFFICE --size 32M --manifest disk/manifest.txt --out gsx.po [--2mg gsx.2mg]
  mkprodos.py --verify image.po|image.hdv|image.2mg [--list]

Manifest lines (blank lines and # comments ignored):
  dir   /APPS
  file  <host path> </ProDOS/PATH> <type hex> <aux hex>
Names: 1-15 chars, A-Z 0-9 '.', first char a letter (ProDOS rules; names are uppercased).
Image: 512-byte blocks, ProDOS block order (.po / .hdv are the same bytes; .2mg adds a 64-byte header).
Volume limit is 32 MiB (65535 blocks). Data forks only; resource forks are not written (extended
files, storage type 5, are not supported yet). Timestamps come from SOURCE_DATE_EPOCH (default 2026-01-01)
so the output is byte-for-byte reproducible.
"""
import argparse, os, re, struct, sys, time

BLK = 512
MAX_BLOCKS = 65535
NAME_RE = re.compile(r"^[A-Z][A-Z0-9.]{0,14}$")


def prodos_datetime():
    t = time.gmtime(int(os.environ.get("SOURCE_DATE_EPOCH", "1767225600")))   # 2026-01-01
    date = ((t.tm_year - 1900) % 100) << 9 | t.tm_mon << 5 | t.tm_mday
    return struct.pack("<HH", date, t.tm_hour << 8 | t.tm_min)


class Node:
    def __init__(self, name, is_dir, data=b"", ftype=0, aux=0):
        self.name, self.is_dir, self.data, self.ftype, self.aux = name, is_dir, data, ftype, aux
        self.kids = {}
        self.key = 0; self.used = 0; self.entry_no = 0; self.parent = None


def parse_size(s):
    m = re.match(r"^(\d+)([KMkm]?)$", s); n = int(m.group(1)) * {"": 1, "K": 1024, "M": 1 << 20}[m.group(2).upper()]
    return min(n // BLK, MAX_BLOCKS) if n // BLK <= MAX_BLOCKS + 1 else n // BLK   # 32M means the 65535-block maximum


def build_tree(manifest, base):
    root = Node("", True)
    def mkdir(path):
        n = root
        for part in [p for p in path.split("/") if p]:
            part = part.upper()
            if not NAME_RE.match(part): sys.exit("bad ProDOS name: %r" % part)
            if part not in n.kids: c = Node(part, True); c.parent = n; n.kids[part] = c
            n = n.kids[part]
            if not n.is_dir: sys.exit("%s is a file" % part)
        return n
    for ln, line in enumerate(open(manifest), 1):
        line = line.split("#")[0].strip()
        if not line: continue
        f = line.split()
        if f[0] == "dir": mkdir(f[1])
        elif f[0] == "file":
            if len(f) != 5: sys.exit("%s:%d: file needs host dest type aux" % (manifest, ln))
            host = f[1] if os.path.isabs(f[1]) else os.path.join(base, f[1])
            dest = f[2].strip("/").split("/"); d = mkdir("/".join(dest[:-1])); name = dest[-1].upper()
            if not NAME_RE.match(name): sys.exit("bad ProDOS name: %r" % name)
            if name in d.kids: sys.exit("duplicate %s" % f[2])
            data = open(host, "rb").read()
            if len(data) >= (1 << 24): sys.exit("file too large: " + host)
            n = Node(name, False, data, int(f[3], 16), int(f[4], 16)); n.parent = d; d.kids[name] = n
        else: sys.exit("%s:%d: unknown directive %r" % (manifest, ln, f[0]))
    return root


class Image:
    def __init__(self, nblocks, volume):
        if not NAME_RE.match(volume.upper()): sys.exit("bad volume name")
        if nblocks > MAX_BLOCKS or nblocks < 64: sys.exit("size must be 32 KiB .. 32 MiB (65535 blocks)")
        self.n = nblocks; self.vol = volume.upper(); self.b = bytearray(nblocks * BLK)
        self.bm_blocks = (nblocks + BLK * 8 - 1) // (BLK * 8)
        self.bm_start = 6; self.next_free = self.bm_start + self.bm_blocks
        self.used = set(range(0, self.next_free))
        self.dt = prodos_datetime()

    def alloc(self, count=1):
        if self.next_free + count > self.n: sys.exit("volume full (%d blocks)" % self.n)
        r = list(range(self.next_free, self.next_free + count)); self.next_free += count; self.used.update(r); return r

    def put(self, blk, data, off=0): self.b[blk * BLK + off: blk * BLK + off + len(data)] = data

    def write_file(self, node):
        data = node.data; nd = max(1, (len(data) + BLK - 1) // BLK)
        if nd == 1:
            [k] = self.alloc(1); self.put(k, data); node.key, node.used, node.storage = k, 1, 1
        elif nd <= 256:
            idx = self.alloc(1)[0]; blocks = self.alloc(nd)
            for i, bk in enumerate(blocks):
                self.put(bk, data[i * BLK:(i + 1) * BLK]); self.b[idx * BLK + i] = bk & 255; self.b[idx * BLK + 256 + i] = bk >> 8
            node.key, node.used, node.storage = idx, nd + 1, 2
        else:
            nidx = (nd + 255) // 256; master = self.alloc(1)[0]; idxs = self.alloc(nidx); blocks = self.alloc(nd)
            for j, ib in enumerate(idxs):
                self.b[master * BLK + j] = ib & 255; self.b[master * BLK + 256 + j] = ib >> 8
                for i in range(256):
                    g = j * 256 + i
                    if g >= nd: break
                    bk = blocks[g]; self.put(bk, data[g * BLK:(g + 1) * BLK]); self.b[ib * BLK + i] = bk & 255; self.b[ib * BLK + 256 + i] = bk >> 8
            node.key, node.used, node.storage = master, nd + nidx + 1, 3

    def entry(self, n):
        e = bytearray(39); name = n.name.encode()
        e[0] = (n.storage << 4) | len(name); e[1:1 + len(name)] = name
        e[0x10] = 0x0F if n.is_dir else n.ftype
        e[0x11:0x13] = struct.pack("<H", n.key); e[0x13:0x15] = struct.pack("<H", n.used)
        size = n.used * BLK if n.is_dir else len(n.data); e[0x15:0x18] = struct.pack("<I", size)[:3]
        e[0x18:0x1C] = self.dt; e[0x1C] = 0; e[0x1D] = 0; e[0x1E] = 0xE3
        e[0x1F:0x21] = struct.pack("<H", n.aux); e[0x21:0x25] = self.dt
        return e

    def build(self, root):
        root.storage = 0xF
        def layout(n):
            """post-order: files first, then own directory blocks; parent pointers filled in after parent allocated."""
            for k in sorted(n.kids):
                c = n.kids[k]
                if c.is_dir: c.storage = 0xD
                else: self.write_file(c)
        # directories need their parent's key/entry before serialising: allocate dir blocks top-down, serialise bottom-up
        order = []
        def collect(n):
            order.append(n)
            for k in sorted(n.kids):
                if n.kids[k].is_dir: collect(n.kids[k])
        collect(root)
        for n in order: layout(n)
        # allocate directory blocks
        per = 13
        for n in order:
            if n is root: n.key = 2; n.used = 4; continue
            n.nb = max(1, (len(n.kids) + 1 + per - 1) // per); n.blocks = self.alloc(n.nb); n.key = n.blocks[0]; n.used = n.nb
        # serialise: parents first so entry numbers exist for the child headers
        for n in order:
            if n is root: self.write_dir_blocks(n, [2, 3, 4, 5], True)
            else: self.write_dir_blocks(n, n.blocks, False)
        # fix root entry numbers for subdir headers (second pass now that every entry_no is known)
        for n in order:
            if n is not root: self.write_dir_blocks(n, n.blocks, False)
        for bk in (2, 3, 4, 5): self.used.add(bk)
        # bitmap
        bm = bytearray(self.bm_blocks * BLK)
        for blk in range(self.n):
            if blk not in self.used: bm[blk >> 3] |= 0x80 >> (blk & 7)
        self.put(self.bm_start, bm)

    def write_dir_blocks(self, node, blocks, is_root):
        kids = [node.kids[k] for k in sorted(node.kids)]; per = 13; nblocks = len(blocks)
        if (len(kids) + 1) > per * nblocks: sys.exit("directory %r full (max %d entries)" % (node.name or "/", per * nblocks - 1))
        for bi, bk in enumerate(blocks):
            self.put(bk, bytes(BLK))
            self.put(bk, struct.pack("<HH", blocks[bi - 1] if bi else 0, blocks[bi + 1] if bi + 1 < nblocks else 0))
            for slot in range(per):
                gi = bi * per + slot; off = 4 + slot * 39
                if gi == 0:
                    h = bytearray(39); nm = (self.vol if is_root else node.name).encode()
                    h[0] = ((0xF if is_root else 0xE) << 4) | len(nm); h[1:1 + len(nm)] = nm
                    if not is_root: h[0x10] = 0x75
                    h[0x18:0x1C] = self.dt; h[0x1E] = 0xE3; h[0x1F] = 39; h[0x20] = per; h[0x21:0x23] = struct.pack("<H", len(kids))
                    if is_root: h[0x23:0x25] = struct.pack("<H", self.bm_start); h[0x25:0x27] = struct.pack("<H", self.n)
                    else: h[0x23:0x25] = struct.pack("<H", getattr(node, "parent_blk", 0)); h[0x25] = getattr(node, "parent_slot", 0); h[0x26] = 39
                    self.put(bk, h, off)
                elif gi - 1 < len(kids):
                    k = kids[gi - 1]; k.parent_blk = bk; k.parent_slot = slot + 1; e = self.entry(k); e[0x25:0x27] = struct.pack("<H", node.key); self.put(bk, e, off)


def make_2mg(data, nblocks):
    hdr = b"2IMG" + b"GSXO" + struct.pack("<HHIIIIIIIIII", 64, 1, 1, 0, nblocks, 64, len(data), 0, 0, 0, 0, 0)[:44]
    hdr = hdr.ljust(64, b"\0"); return hdr + data


# ---------------- reader / verifier ----------------
class Bad(Exception): pass

def load_image(path):
    d = open(path, "rb").read()
    if d[:4] == b"2IMG":
        off, ln = struct.unpack_from("<II", d, 0x18); fmt = struct.unpack_from("<I", d, 0x0C)[0]
        if fmt != 1: raise Bad("2mg is not in ProDOS order")
        d = d[off:off + ln]
    if len(d) % BLK: raise Bad("size not a multiple of 512")
    return d

def read_file_blocks(d, storage, key, eof):
    def blk(n):
        if n == 0: return bytes(BLK)                       # sparse file: block 0 stands for a hole of zeros
        if n * BLK + BLK > len(d): raise Bad("block %d out of range" % n)
        return d[n * BLK:(n + 1) * BLK]
    blocks, meta = [], []
    if storage == 1: blocks = [key]
    elif storage == 2:
        idx = blk(key); meta.append(key)
        blocks = [idx[i] | idx[256 + i] << 8 for i in range(256)]
    elif storage == 3:
        m = blk(key); meta.append(key)
        for j in range(128):
            ib = m[j] | m[256 + j] << 8
            if ib == 0 and j * 256 * BLK >= eof: continue
            meta.append(ib); idx = blk(ib) if ib else bytes(BLK)
            blocks += [idx[i] | idx[256 + i] << 8 for i in range(256)]
    else: raise Bad("unsupported storage type %d" % storage)
    need = max(1, (eof + BLK - 1) // BLK); blocks = blocks[:need]
    data = b"".join(blk(b) for b in blocks)[:eof]
    return data, meta + blocks

def verify(path, want_list=False, strict=True):
    """strict=False accepts volumes made by GS/OS (sparse files, ORCA output) and skips the used/free bitmap checks."""
    d = load_image(path); n = len(d) // BLK; claimed = {}; files = []
    def claim(b, who):
        if b >= n: raise Bad("%s uses block %d beyond volume" % (who, b))
        if b in claimed: raise Bad("block %d claimed by both %s and %s" % (b, claimed[b], who))
        claimed[b] = who
    for b in range(0, 2): claim(b, "boot")
    hdr = d[2 * BLK + 4: 2 * BLK + 4 + 39]
    if hdr[0] >> 4 != 0xF: raise Bad("no volume directory header")
    vol = hdr[1:1 + (hdr[0] & 15)].decode(); total = struct.unpack_from("<H", hdr, 0x25)[0]; bmp = struct.unpack_from("<H", hdr, 0x23)[0]
    if total != n: raise Bad("header says %d blocks, image has %d" % (total, n))
    bmb = (n + BLK * 8 - 1) // (BLK * 8)
    for b in range(bmp, bmp + bmb): claim(b, "bitmap")
    def walk_dir(key, path, parent_hdr_blk):
        b = key; first = True; count = 0; seen = set()
        while b:
            if b in seen: raise Bad("directory loop")
            seen.add(b); claim(b, "dir " + path)
            blk = d[b * BLK:(b + 1) * BLK]; nxt = struct.unpack_from("<H", blk, 2)[0]
            for slot in range(13):
                e = blk[4 + slot * 39: 4 + (slot + 1) * 39]; st = e[0] >> 4
                if b == key and slot == 0: continue
                if st == 0: continue
                name = e[1:1 + (e[0] & 15)].decode(); fkey = struct.unpack_from("<H", e, 0x11)[0]; used = struct.unpack_from("<H", e, 0x13)[0]
                eof = int.from_bytes(e[0x15:0x18], "little"); ft = e[0x10]; aux = struct.unpack_from("<H", e, 0x1F)[0]
                if struct.unpack_from("<H", e, 0x25)[0] != key: raise Bad("%s%s: header pointer mismatch" % (path, name))
                count += 1
                if st == 0xD:
                    if ft != 0x0F: raise Bad("subdir type")
                    walk_dir(fkey, path + name + "/", b)
                else:
                    data, blocks = read_file_blocks(d, st, fkey, eof)
                    for x in blocks:
                        if x: claim(x, path + name)
                    if strict and used != len(blocks): raise Bad("%s%s: blocks_used %d != %d" % (path, name, used, len(blocks)))
                    files.append((path + name, ft, aux, data))
            b = nxt
        return count
    walk_dir(2, "/", 0)
    bm = d[bmp * BLK: bmp * BLK + bmb * BLK]
    for blk in range(n if strict else 0):
        free = bool(bm[blk >> 3] & (0x80 >> (blk & 7)))
        if free and blk in claimed: raise Bad("block %d (%s) marked free but in use" % (blk, claimed[blk]))
        if not free and blk not in claimed: raise Bad("block %d marked used but unreferenced" % blk)
    return vol, n, files


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--volume", default="GSX.OFFICE"); ap.add_argument("--size", default="32M"); ap.add_argument("--manifest")
    ap.add_argument("--out"); ap.add_argument("--2mg", dest="mg"); ap.add_argument("--verify"); ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if a.verify:
        try: vol, n, files = verify(a.verify)
        except Bad as e: print("INVALID:", e); return 1
        print("OK: volume /%s, %d blocks, %d files" % (vol, n, len(files)))
        if a.list:
            for p, t, x, dat in files: print("  %-40s type $%02X aux $%04X %8d bytes" % (p, t, x, len(dat)))
        return 0
    if not (a.manifest and a.out): ap.error("--manifest and --out required")
    root = build_tree(a.manifest, os.path.dirname(os.path.abspath(a.manifest)))
    img = Image(parse_size(a.size), a.volume); img.build(root)
    open(a.out, "wb").write(img.b)
    if a.mg: open(a.mg, "wb").write(make_2mg(bytes(img.b), img.n))
    print("wrote %s (%d blocks, %d used)" % (a.out, img.n, len(img.used)))
    return 0

if __name__ == "__main__": sys.exit(main())
