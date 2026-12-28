#!/usr/bin/env python3
"""QFRM frame-dump reader/differ (format: ../DESIGN.md).

  qfrm.py info FILE
  qfrm.py hashes FILE [OUT.txt]        one line per record: seq cl_time sha1(pixels+palette) sha1(view)
  qfrm.py cmp A B [--all]              per-frame comparison, first divergence
  qfrm.py png FILE IDX OUT.png
  qfrm.py heat A B FC OUT.png [--scale=N]   A | B | diff mask (red = differs), by host_framecount
Frames are aligned by host_framecount (last record per frame); fc 0 (level load) is skipped.
"""
import hashlib
import struct
import sys

import numpy as np

HDR = 52
PAL = 768


def load(path):
    raw = np.memmap(path, dtype=np.uint8, mode="r")
    w, h = struct.unpack_from("<II", raw, 12)
    rec = HDR + PAL + w * h
    assert len(raw) % rec == 0, f"{path}: size {len(raw)} not a multiple of {rec}"
    recs = raw.reshape(-1, rec)
    assert bytes(recs[0, :4]) == b"QFRM", f"{path}: bad magic"
    return recs, w, h


def header(r):
    seq, fc, w, h = struct.unpack_from("<IIII", r, 4)
    t = struct.unpack_from("<d", r, 20)[0]
    org = struct.unpack_from("<3f", r, 28)
    ang = struct.unpack_from("<3f", r, 40)
    return dict(seq=seq, framecount=fc, time=t, org=org, ang=ang)


def pixels(r, w, h):
    return np.asarray(r[HDR + PAL:]).reshape(h, w)


def palette(r):
    return np.asarray(r[HDR:HDR + PAL]).reshape(256, 3)


def view_bytes(r):
    return bytes(r[20:HDR])  # cl.time + vieworg + viewangles


def frame_hash(r):
    return hashlib.sha1(bytes(r[HDR:])).hexdigest()  # palette + pixels


def rgb(r, w, h):
    return palette(r)[pixels(r, w, h)]


def cmd_info(path):
    recs, w, h = load(path)
    a, b = header(recs[0]), header(recs[-1])
    print(f"{path}: {len(recs)} records {w}x{h}")
    print(f"  first seq={a['seq']} fc={a['framecount']} t={a['time']:.4f}")
    print(f"  last  seq={b['seq']} fc={b['framecount']} t={b['time']:.4f}")


def cmd_hashes(path, out=None):
    recs, w, h = load(path)
    lines = [f"{header(r)['seq']} {header(r)['time']!r} {frame_hash(r)} "
             f"{hashlib.sha1(view_bytes(r)).hexdigest()}" for r in recs]
    text = "\n".join(lines) + "\n"
    if out:
        open(out, "w").write(text)
    else:
        sys.stdout.write(text)


def by_frame(recs):
    """host_framecount -> last record of that frame; fc 0 (level load, console) is skipped."""
    m = {}
    for r in recs:
        fc = struct.unpack_from("<I", r, 8)[0]
        if fc:
            m[fc] = r
    return m


def rng_states(path):
    """seq -> rand state from the .rng sidecar (None if absent)."""
    try:
        lines = open(path + ".rng").read().split("\n")
    except OSError:
        return None
    return {int(a): b for a, b in (l.split() for l in lines[1:] if l)}


def compare(pa, pb, show_all=False):
    """Frames aligned by host_framecount. Return (first divergent fc or None, rows, nA, nB)."""
    A, w, h = load(pa)
    B, w2, h2 = load(pb)
    assert (w, h) == (w2, h2)
    FA, FB = by_frame(A), by_frame(B)
    first = None
    rows = []
    for i in sorted(set(FA) & set(FB)):
        ra, rb = FA[i], FB[i]
        view_eq = view_bytes(ra) == view_bytes(rb)
        pal_eq = bytes(ra[HDR:HDR + PAL]) == bytes(rb[HDR:HDR + PAL])
        pa_, pb_ = pixels(ra, w, h), pixels(rb, w, h)
        diff = pa_ != pb_
        nd = int(diff.sum())
        if view_eq and pal_eq and nd == 0:
            continue
        row = dict(i=i, view_eq=view_eq, pal_eq=pal_eq, ndiff=nd)
        if nd:
            ys, xs = np.nonzero(diff)
            row["bbox"] = (int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max()))
        if not view_eq:
            row["a"], row["b"] = header(ra), header(rb)
        rows.append(row)
        if first is None:
            first = i
        if not show_all and len(rows) >= 20:
            break
    return first, rows, len(FA), len(FB)


def cmd_cmp(pa, pb, show_all=False):
    first, rows, na, nb = compare(pa, pb, show_all)
    print(f"frames (fc>=1): A={na} B={nb}")
    ra, rb = rng_states(pa), rng_states(pb)
    if ra and rb:
        A, _, _ = load(pa)
        B, _, _ = load(pb)
        fa = {struct.unpack_from("<I", A[k], 8)[0]: v for k, v in ra.items()}
        fb = {struct.unpack_from("<I", B[k], 8)[0]: v for k, v in rb.items()}
        bad = [fc for fc in sorted(set(fa) & set(fb)) if fc and fa[fc] != fb[fc]]
        print(f"first rand-state divergence: fc {bad[0]}" if bad else "rand state identical")
    if first is None:
        print("IDENTICAL over common range" + ("" if na == nb else " (counts differ)"))
        return 0
    print(f"first divergent frame: fc {first}")
    for r in rows:
        extra = ""
        if not r["view_eq"]:
            a, b = r["a"], r["b"]
            extra = (f" A t={a['time']!r} org={a['org']} ang={a['ang']}"
                     f" | B t={b['time']!r} org={b['org']} ang={b['ang']}")
        print(f"  fc {r['i']}: view_eq={r['view_eq']} pal_eq={r['pal_eq']} "
              f"ndiff={r['ndiff']} bbox={r.get('bbox')}{extra}")
    return 1


def cmd_png(path, idx, out):
    from PIL import Image
    recs, w, h = load(path)
    Image.fromarray(rgb(recs[int(idx)], w, h).astype(np.uint8)).save(out)


def cmd_heat(pa, pb, idx, out, scale=2):
    from PIL import Image
    A, w, h = load(pa)
    B, _, _ = load(pb)
    a, b = by_frame(A)[int(idx)], by_frame(B)[int(idx)]
    ia, ib = rgb(a, w, h), rgb(b, w, h)
    diff = pixels(a, w, h) != pixels(b, w, h)
    mask = (ia // 3).copy()  # dimmed A as context
    mask[diff] = (255, 0, 0)
    img = np.concatenate([ia, ib, mask], axis=1).astype(np.uint8)
    Image.fromarray(img).resize((img.shape[1] * scale, img.shape[0] * scale),
                                Image.NEAREST).save(out)


def selftest():
    import os
    import tempfile
    w, h = 4, 2
    def rec(seq, px):
        hdr = b"QFRM" + struct.pack("<IIII", seq, seq + 1, w, h) + struct.pack("<d", seq * 0.05)
        hdr += struct.pack("<6f", *([0.0] * 6))
        return hdr + bytes(PAL) + bytes(px)
    d = tempfile.mkdtemp()
    a, b = os.path.join(d, "a"), os.path.join(d, "b")
    open(a, "wb").write(rec(0, [0] * 8) + rec(1, [0] * 8))
    open(b, "wb").write(rec(0, [0] * 8) + rec(1, [0] * 7 + [5]))
    first, rows, _, _ = compare(a, b)
    assert first == 2 and rows[0]["ndiff"] == 1 and rows[0]["bbox"] == (3, 1, 3, 1)
    assert compare(a, a)[0] is None
    print("selftest ok")


if __name__ == "__main__":
    args = [x for x in sys.argv[1:] if not x.startswith("--")]
    flags = [x for x in sys.argv[1:] if x.startswith("--")]
    cmd = args[0] if args else "help"
    if cmd == "info":
        cmd_info(args[1])
    elif cmd == "hashes":
        cmd_hashes(*args[1:3])
    elif cmd == "cmp":
        sys.exit(cmd_cmp(args[1], args[2], "--all" in flags))
    elif cmd == "png":
        cmd_png(*args[1:4])
    elif cmd == "heat":
        sc = next((int(f.split("=")[1]) for f in flags if f.startswith("--scale=")), 2)
        cmd_heat(*args[1:5], scale=sc)
    elif cmd == "selftest":
        selftest()
    else:
        print(__doc__)
