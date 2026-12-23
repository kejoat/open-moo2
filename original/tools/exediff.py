# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Compare two builds of the MOO2 DOS EXE (LE behind the DOS/4G stub) object by object.

Usage: py -3 -I original/tools/exediff.py <old.exe> <new.exe> [--gap N] [--verbose] [--list-fixups]

Own LE parser (header, object table, fixup tables). Both images are cut into objects; every site that carries a
fixup is zeroed, so a moved data base does not show up as a change; the fixup targets (object, offset) are compared
separately. Prints the structure, the changed ranges per object (merged when closer than --gap bytes) and the
fixup differences. Output only offsets and sizes; the game bytes are never written anywhere.
"""
import argparse
import logging
import re
import struct

log = logging.getLogger("exediff")
BW_DATA_BASE = 0x26654  # start of the BW kernel part in the DOS/4G bound EXE (see docs/re/ghidra.md)


def load(path):
    """Reads an EXE: the LE objects with their bytes."""
    d = open(path, "rb").read()
    m = re.search(rb"LE\x00\x00\x00\x00\x00\x00[\x02\x03]\x00\x01\x00", d)
    if not m:
        raise SystemExit(f"{path}: no LE header found")
    off = m.start()
    u32 = lambda o: struct.unpack_from("<I", d, off + o)[0]
    hdr = dict(npages=u32(0x14), eip_obj=u32(0x18), eip=u32(0x1C), pagesize=u32(0x28), lastbytes=u32(0x2C),
               objtab=u32(0x40), nobj=u32(0x44), fixpagetab=u32(0x68), fixrec=u32(0x6C), datapages=u32(0x80), off=off)
    objs = []
    for i in range(hdr["nobj"]):
        vs, base, flags, pgi, npg, _ = struct.unpack_from("<6I", d, off + hdr["objtab"] + 24 * i)
        objs.append(dict(vsize=vs, base=base, flags=flags, first=pgi, npages=npg))
    ps = hdr["pagesize"]
    pbase = BW_DATA_BASE + hdr["datapages"]
    raw = b"".join(d[pbase + i * ps: pbase + (i + 1) * ps] if i < hdr["npages"] - 1
                   else d[pbase + i * ps: pbase + i * ps + hdr["lastbytes"]] for i in range(hdr["npages"]))
    fpt = [u32(hdr["fixpagetab"] + 4 * i) for i in range(hdr["npages"] + 1)]
    fixups = []  # (linear offset in the page stream, target object index, target offset)
    for p in range(hdr["npages"]):
        o, e = off + hdr["fixrec"] + fpt[p], off + hdr["fixrec"] + fpt[p + 1]
        while o < e:
            flags = d[o + 1]
            so = struct.unpack_from("<h", d, o + 2)[0]
            o += 4
            if flags & 3:
                raise SystemExit(f"{path}: unsupported fixup target type {flags & 3} on page {p}")
            ob = struct.unpack_from("<H", d, o)[0] if flags & 0x40 else d[o]
            o += 2 if flags & 0x40 else 1
            t = struct.unpack_from("<I", d, o)[0] if flags & 0x10 else struct.unpack_from("<H", d, o)[0]
            o += 4 if flags & 0x10 else 2
            fixups.append((p * ps + so, ob - 1, t))
    images, start = [], 0
    for ob in objs:
        images.append(bytearray(raw[start:start + ob["npages"] * ps]))
        start += ob["npages"] * ps
    fx = [dict() for _ in objs]
    for lin, tob, t in fixups:
        k = 0
        while k + 1 < len(objs) and lin >= sum(o["npages"] for o in objs[:k + 1]) * ps:
            k += 1
        lo = lin - sum(o["npages"] for o in objs[:k]) * ps
        for j in range(4):
            if 0 <= lo + j < len(images[k]):
                images[k][lo + j] = 0
        fx[k][lo] = (tob, t)
    return dict(hdr=hdr, objs=objs, img=images, fx=fx, size=len(d))


def ranges(a, b, gap):
    """Differing byte ranges, joined when closer than gap."""
    out, s, last = [], None, None
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            if s is None:
                s = last = i
            elif i - last > gap:
                out.append((s, last + 1))
                s = i
            last = i
    if s is not None:
        out.append((s, last + 1))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("old")
    ap.add_argument("new")
    ap.add_argument("--gap", type=int, default=2)
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--list-fixups", action="store_true",
                    help="list every fixup site that exists in one build only or points to another target")
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    A, B = load(a.old), load(a.new)
    for tag, X in (("old", A), ("new", B)):
        log.info("%s: %d B, pages %d, EIP obj%d+%#x, distinct fixup sites %d", tag, X["size"], X["hdr"]["npages"],
                 X["hdr"]["eip_obj"], X["hdr"]["eip"], sum(len(f) for f in X["fx"]))
        for i, o in enumerate(X["objs"]):
            log.info("  obj%d base %#x vsize %#x flags %#x pages %d", i + 1, o["base"], o["vsize"], o["flags"], o["npages"])
    for k in range(min(len(A["objs"]), len(B["objs"]))):
        ia, ib = A["img"][k], B["img"][k]
        rs = ranges(ia, ib, a.gap)
        raw = sum(1 for i in range(min(len(ia), len(ib))) if ia[i] != ib[i])
        log.info("obj%d: %d differing bytes, %d ranges (gap %d), image sizes %#x/%#x", k + 1, raw, len(rs), a.gap, len(ia), len(ib))
        for s, e in rs:
            log.info("  +%#x size %d (old VA %#x)", s, e - s, A["objs"][k]["base"] + s)
        tail = [i for i in range(len(ia), len(ib)) if ib[i]]
        if tail:
            log.info("  new bytes beyond the old image: %d non-zero, +%#x..+%#x", len(tail), tail[0], tail[-1])
        fa, fb = A["fx"][k], B["fx"][k]
        log.info("  fixups only old %d, only new %d (inside old image %d), changed target %d",
                 sum(1 for x in fa if x not in fb), sum(1 for x in fb if x not in fa),
                 sum(1 for x in fb if x not in fa and x < len(ia)), sum(1 for x in fa if x in fb and fa[x] != fb[x]))
        if a.list_fixups:
            # target = (object index, offset); printed as object number + offset, comparable across builds
            base = A["objs"][k]["base"]
            for x in sorted(set(fa) | set(fb)):
                if fa.get(x) != fb.get(x):
                    t = lambda v: "-" if v is None else f"obj{v[0] + 1}+{v[1]:#x}"
                    log.info("    site VA %#x: old %s, new %s", base + x, t(fa.get(x)), t(fb.get(x)))


if __name__ == "__main__":
    main()
