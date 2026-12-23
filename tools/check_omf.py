#!/usr/bin/env python3
"""Fail if a linked program refers to a load segment it does not have.

ORCA's linker has written such references (segment 46 of 25) for a large program: the build reports success and the
program then stops at launch with system error $1101 (docs/lessons-gsx.md, L-060). Usage: check_omf.py FILE..."""
import struct, sys


def bad_refs(d):
    segs, o = [], 0
    while o + 44 < len(d):
        count = struct.unpack_from("<I", d, o)[0]
        if not count: break
        segs.append((o, struct.unpack_from("<H", d, o + 34)[0], struct.unpack_from("<H", d, o + 42)[0]))
        o += count
    have, bad = {n for _, n, _ in segs}, set()
    for o, num, data in segs:
        if struct.unpack_from("<H", d, o + 20)[0] & 0x1F == 0x01 and num == 1: continue    # ~ExpressLoad
        p = o + data
        while d[p]:
            op = d[p]; p += 1
            if op == 0xF2: p += 4 + struct.unpack_from("<I", d, p)[0]                    # LCONST
            elif op == 0xF1: p += 4                                                      # DS
            elif op == 0xE2: p += 10                                                     # RELOC
            elif op == 0xF5: p += 6                                                      # cRELOC
            elif op == 0xE3:                                                             # INTERSEG
                seg = struct.unpack_from("<H", d, p + 8)[0]; p += 14
                if seg not in have: bad.add(seg)
            elif op == 0xF6:                                                             # cINTERSEG
                seg = d[p + 4]; p += 7
                if seg not in have: bad.add(seg)
            elif op == 0xF7:                                                             # SUPER
                n, kind = struct.unpack_from("<IB", d, p); p += 4 + n
                # types 2..13, 14..25, 26..37 name a segment for one reference shape each; there are no higher ones
                if kind > 37: bad.add(kind)
                elif kind >= 14 and (kind - 14) % 12 + 1 not in have: bad.add(kind)
            else: raise ValueError("segment %d: unknown OMF record $%02X" % (num, op))
    return bad


if __name__ == "__main__":
    failed = 0
    for f in sys.argv[1:]:
        b = bad_refs(open(f, "rb").read())
        if b: print("%s: references to missing segments (%s): it will not load" % (f, sorted(b))); failed = 1
    sys.exit(failed)
