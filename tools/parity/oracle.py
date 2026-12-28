#!/usr/bin/env python3
"""DOS Quake 1.08 parity oracle.

Replays demo1-3 in a Chocolate Quake build configured with -DFRAMEDUMP=ON and
checks the hash of every frame against frames captured from MS-DOS QUAKE.EXE
1.08 (ref/demoN.txt). Exit status 0 means every frame matches, except frames
listed in known.txt, which are reported but do not fail the run.

  tools/parity/oracle.py --exe build/src/chocolate-quake --id1 /path/to/id1 [demo1 demo2 demo3]

Run protocol (identical to the 1.08 capture): 320x200, fresh config,
host_framerate 0.05, viewsize 100, gamma 1, con_notifytime -1, sound off,
timedemo. The rand() state at timedemo start is copied from the 1.08 capture
(-framedump-rng), because it depends on how many frames the clock skipped
before the demo started.

Reference line format: <host_framecount> <sha1(palette+pixels)> <sha1(cl.time+vieworg+viewangles)> <rand state>
Frame = last VID_Update of each host frame; host_framecount 0 (level load) is skipped.
"""
import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HDR, PAL = 52, 768


def read_frames(dump):
    """host_framecount -> (frame sha1, view sha1, seq) from a QFRM dump."""
    frames = {}
    with open(dump, "rb") as f:
        data = f.read()
    if not data:
        return frames
    w, h = struct.unpack_from("<II", data, 12)
    size = HDR + PAL + w * h
    if len(data) % size:
        sys.exit(f"{dump}: truncated dump")
    for off in range(0, len(data), size):
        assert data[off:off + 4] == b"QFRM"
        seq, fc = struct.unpack_from("<II", data, off + 4)
        if fc:
            frames[fc] = (hashlib.sha1(data[off + HDR:off + size]).hexdigest(),
                          hashlib.sha1(data[off + 20:off + HDR]).hexdigest(), seq)
    return frames


def read_rng(path):
    lines = open(path).read().split("\n")
    start = lines[0].split()[1]
    return start, {int(a): b for a, b in (l.split() for l in lines[1:] if l)}


def write_ref(dump, out):
    """Turn a 1.08 capture (QFRM + .rng sidecar) into a reference file."""
    start, rng = read_rng(dump + ".rng")
    with open(out, "w") as f:
        f.write(f"timedemo_end {start}\n")
        for fc, (fh, vh, seq) in sorted(read_frames(dump).items()):
            f.write(f"{fc} {fh} {vh} {rng[seq]}\n")


def read_ref(path):
    lines = open(path).read().split("\n")
    start = lines[0].split()[1]
    ref = {}
    for l in lines[1:]:
        if l:
            fc, fh, vh, r = l.split()
            ref[int(fc)] = (fh, vh, r)
    return start, ref


def read_known(demo):
    """known.txt: '<demo> <first_fc>-<last_fc> <reason>' lines; flagged, not failures."""
    known = []
    path = os.path.join(HERE, "known.txt")
    for l in open(path) if os.path.exists(path) else []:
        if l.strip() and not l.startswith("#"):
            d, span, reason = l.split(None, 2)
            a, b = map(int, span.split("-"))
            if d == demo:
                known.append((a, b, reason.strip()))
    return known


def find_pak(id1, name):
    for f in os.listdir(id1):
        if f.lower() == name:
            return os.path.abspath(os.path.join(id1, f))
    sys.exit(f"{name} not found in {id1}")


def run_demo(exe, id1, demo, rng, out):
    base = tempfile.mkdtemp(prefix="parity-")
    try:
        os.mkdir(os.path.join(base, "id1"))
        for pak in ("pak0.pak", "pak1.pak"):
            os.symlink(find_pak(id1, pak), os.path.join(base, "id1", pak))
        # "-1" on the command line would end the +command, so it goes here.
        with open(os.path.join(base, "id1", "autoexec.cfg"), "w") as f:
            f.write("con_notifytime -1\n")
        cmd = [exe, "-basedir", base, "-nosound", "-nocdaudio", "-nojoy",
               "-framedump", out, "-framedump-rng", rng,
               "+vid_mode", "3", "+aspect_correction", "0", "+viewsize", "100",
               "+gamma", "1", "+cl_dlight108", "1", "+host_framerate", "0.05", "+timedemo", demo]
        log = open(out + ".log", "w")
        env = dict(os.environ, SDL_VIDEODRIVER=os.environ.get("SDL_VIDEODRIVER", "dummy"))
        # No input: a gamepad or terminal key would open the menu mid-demo.
        r = subprocess.run(cmd, env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                       timeout=600)
        log.close()
        if r.returncode:
            sys.exit(f"{demo}: chocolate-quake exited with {r.returncode}, see {out}.log")
    finally:
        shutil.rmtree(base)


def check(demo, frames, rng, ref, known):
    fails, flagged = [], []
    for fc in sorted(ref):
        got = frames.get(fc)
        want = ref[fc]
        bad = []
        if got is None:
            bad.append("missing")
        else:
            if got[1] != want[1]:
                bad.append("view")
            if got[0] != want[0]:
                bad.append("pixels")
            if rng.get(got[2]) != want[2]:
                bad.append("rand")
        if bad:
            reason = next((r for a, b, r in known if a <= fc <= b), None)
            (flagged if reason else fails).append((fc, bad, reason))
    extra = sorted(set(frames) - set(ref))
    print(f"{demo}: {len(ref)} reference frames, {len(frames)} dumped, "
          f"{len(fails)} divergent, {len(flagged)} known")
    if extra:
        print(f"  extra frames not in reference: {extra[:5]}...")
        fails.append((extra[0], ["extra"], None))
    if fails:
        fc, bad, _ = fails[0]
        print(f"  FIRST DIVERGENT FRAME: {fc} ({', '.join(bad)})")
        for part in ("view", "pixels", "rand"):
            hit = [fc for fc, b, _ in fails if part in b]
            print(f"  {part:6s}: {len(hit)} divergent frames" + (f", first {hit[0]}" if hit else ""))
    for a, b, r in known:
        n = sum(1 for fc, _, why in flagged if a <= fc <= b)
        if n:
            print(f"  known {a}-{b}: {n} frames differ ({r})")
    return not fails


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--exe", help="chocolate-quake built with -DFRAMEDUMP=ON")
    p.add_argument("--id1", help="directory holding pak0.pak and pak1.pak")
    p.add_argument("--keep", help="directory to keep the dumps in")
    p.add_argument("--make-ref", metavar="CAPTURE", help="write a reference from a 1.08 QFRM capture")
    p.add_argument("demos", nargs="*", default=["demo1", "demo2", "demo3"])
    a = p.parse_args()
    if a.make_ref:
        write_ref(a.make_ref, os.path.join(HERE, "ref", a.demos[0] + ".txt"))
        return 0
    if not (a.exe and a.id1):
        p.error("--exe and --id1 are required")
    ok = True
    tmp = a.keep or tempfile.mkdtemp(prefix="parity-dumps-")
    os.makedirs(tmp, exist_ok=True)
    for demo in a.demos:
        start, ref = read_ref(os.path.join(HERE, "ref", demo + ".txt"))
        out = os.path.join(tmp, demo + ".qfrm")
        run_demo(os.path.abspath(a.exe), a.id1, demo, start, out)
        _, rng = read_rng(out + ".rng")
        ok &= check(demo, read_frames(out), rng, ref, read_known(demo))
    if not a.keep:
        shutil.rmtree(tmp)
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
