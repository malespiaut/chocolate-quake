# DOS Quake 1.08 parity oracle

`oracle.py` is the acceptance test for matching MS-DOS Quake 1.08's software
renderer frame for frame, palette index for palette index.

    cmake -S . -B build-framedump -G Ninja -DCMAKE_BUILD_TYPE=Release -DFRAMEDUMP=ON
    cmake --build build-framedump
    tools/parity/oracle.py --exe build-framedump/src/chocolate-quake --id1 /path/to/id1

`--id1` must hold the registered `pak0.pak` and `pak1.pak` (file names are
matched case-insensitively). Exit status 0 means every frame of demo1-3 matches.

- `ref/demoN.txt`: per-frame hashes captured from QUAKE.EXE 1.08 running in
  QEMU/FreeDOS (deterministic `-icount`), read through gdb at `VID_Update`.
  Columns: host_framecount, sha1(palette + pixels), sha1(cl.time + vieworg +
  viewangles), rand() state. First line: rand() state when the timedemo starts.
- `known.txt`: frame ranges where a difference is deliberate. They are reported,
  not failed. The ranges cover whole frames, so nothing else in them is checked.
- `qfrm.py`: reads `-framedump` files; `cmp`, `heat` (difference heatmap), `png`.

The `-framedump` build writes one record per `VID_Update` during a timedemo:
cl.time, vieworg, viewangles, the raw palette given to `VID_SetPalette`, and the
320x200 buffer, plus a `.rng` file with the rand() state per record.

`FINDINGS.md` lists every divergence found, its cause, its fix branch and the
WinQuake 1.09 versus DOS differences. With all fix branches merged, the oracle
passes.
