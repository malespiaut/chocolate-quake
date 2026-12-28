# Chocolate Quake vs MS-DOS Quake 1.08: findings

Reference: QUAKE.EXE 1.08 (DJGPP 2.0x, CWSDPMI), registered pak0/pak1, demo1-3.
Protocol: `timedemo`, `host_framerate 0.05`, 320x200, viewsize 100, gamma 1,
fresh config, no sound/CD/joystick, `con_notifytime -1`, aspect correction off.
DOS 1.08 was run three times in QEMU (TCG, `-icount`): identical frame and rand()
hashes each time. With the rand() state synced at timedemo start (`-framedump-rng`),
Chocolate runs are identical too. Frames align by `host_framecount`; every engine
renders 969 / 985 / 1090 frames.

Result: parity/oracle merged with the 15 branches below passes: 0 divergent frames
in demo1-3. The only exceptions are frames 1-12 of each demo, listed in `known.txt`.
Leaving out any one branch fails the oracle.

## Divergence table

Cause: (a) 1.08 -> 1.09 source change, (b) WinQuake-only path, (c) Chocolate port
change, (d) platform effect (asm vs C, x87 vs SSE, libc rand, 32 vs 64 bit).
"First frame" and "px" are measured with all the other branches applied and this
one left out (demo1 / demo2 / demo3; px counts frames after 12).

| First frame | Region | Cause | Function | Fix branch | px without it | Status |
|---|---|---|---|---|---|---|
| 1 | console text while it retracts | a/b/c | version banner "(WinQuake) 1.09", startup lines | none (`known.txt`) | frames 1-12 | kept deliberately |
| 13 (rand) | every rand()-driven effect: dlight radius, particles, syncbase | d | libc rand(): 1.08 links the DJGPP 2.0x LCG plus xorshift routine | parity/djgpp-rand | rand diverges on every frame | approved |
| 13 / 19 / 14 | view state (roll, z, pitch, yaw) | d | V_CalcRoll, V_CalcViewRoll, V_CalcBob, V_CalcRefdef, V_ParseDamage, CL_RelinkEntities, AngleVectors, VectorNormalize (x87 extended evaluation) | parity/view-x87-precision | 917 / 817 / 668 | approved with notes |
| 822 / 146 / 1056 | centerprint text, one row low | d | SCR_EraseCenterString / SCR_DrawCenterString / SCR_DrawNotifyString: `vid.height * 0.35` is exact on x87 (69), rounds to 70.0 in a double | parity/centerprint-y | 22512 / 35538 / 18902 | approved with notes |
| 13 | 3D view, scattered | d | Sys_LowFPPrecision / Sys_HighFPPrecision: DOS renders with chop rounding | parity/render-chop-rounding | 21754 / 27130 / 26504 | approved with notes |
| 13 | every textured world surface | d | D_DrawSpans16 (asm d_draw16.s, `d_subdiv16 1`); the C build only has D_DrawSpans8 | parity/spans16 | 2555675 / 2973120 / 4565036 | approved with notes |
| 29 / 45 / 13 | alias model interiors | d | D_DrawSubdiv / D_DrawNonSubdiv triangle order; D_PolysetDrawSpans8 packed-register carries (d_polysa.s) | parity/polyset-asm | 4103 / 3017 / 4008 | approved with notes |
| 16 / 96 / 29 | alias model edges clipped by the view (mostly the weapon) | d | R_Alias_clip_left/right/top/bottom base vertex (r_aclipa.s) | parity/aliasclip-asm | 4000 / 1466 / 1432 | approved with notes |
| 346 / 76 / 125 | rooms lit by repeated muzzle flashes | a | CL_AllocDlight: 1.09 added `dlight_t.key` reuse; 1.08 stacks a second light | parity/dlight-108 | 585907 / 906328 / 34569 | behind `cl_dlight108` (default 0 keeps 1.09) |
| 18 / 14 / 16 | world surfaces, about 1 px per frame | c | VID_ApplyMode: `320.0f/240.0f` where id writes `320.0/240.0` (aspect 1 ulp high) | parity/aspect-double | 360 / 362 / 301 | approved |
| 14 / 13 / 14 | world surfaces, a few px per frame | d | D_CalcGradients `+ 0.5`: DOS rounds the sum to 24 bits | parity/gradient-round | 972 / 1660 / 804 | approved |
| 35 / 104 / 50 | span boundaries along edges | d | R_EmitEdge: r_drawa.s projects under `ceil_cw` (round up) | parity/emitedge-ceil (stacked on render-chop-rounding) | 54 / 50 / 110 | approved with notes |
| 228 / 38 / 13 | overlapping bmodels (doors, lifts) | d | R_LeadingEdge 1/z sort: r_edgea.s uses float 0.999/1.001, id's C double 0.99/1.01 | parity/leadingedge-asm | 32 / 2 / 308 | approved |
| 120 / - / - | alias model rims | d | R_AliasTransformAndProjectFinalVerts summation order (r_aliasa.s) | parity/alias-xform-order | 6 / 0 / 0 | approved |
| - / 459 / - | weapon and models next to a floor or ceiling less than 2 units away (demo2 fc 709: DOS hides the weapon) | d | D_DrawZSpans near-z clamp (d_draw.s) | parity/zspans-asm | 0 / 1769 / 0 | approved with notes |
| 909 / 112 / - | edges clipped by the view planes | d | R_TransformFrustum from R_SetupFrame runs at 64-bit x87 precision | parity/frustum-x87 | 1 / 7 / 0 | approved with notes |

Every branch is off `main`, except parity/emitedge-ceil (needs render-chop-rounding);
parity/oracle (the dump and the oracle) sits on parity/djgpp-rand. The
`-ffp-contract=off` flag (on view-x87-precision and spans16) is required by every
float-order fix on targets with FMA (aarch64), so the set must be merged together.

Nothing is unmatched in demo1-3 under this protocol. Not covered: other resolutions
(the reference exists only for 320x200), other demos or maps, and aarch64/MSVC builds.

## WinQuake 1.09 vs DOS: what 1.09 introduced

From id's 1.09 source (built for DOS with DJGPP, asm and C) compared with 1.08 and
Chocolate Quake (a WinQuake 1.09 C descendant):

- **Source changes 1.08 -> 1.09 (a)**: `CL_AllocDlight` gained the `key` field and
  reuses an entity's light (1.08: 32 slots of 28 bytes, first expired slot or
  slot 0). The version banner. With the libc rand difference removed, id's 1.09
  asm built for DOS still differs from 1.08 in 87 demo2 frames: the dlight change,
  plus isolated 1-13 px spots in eight frames (demo1 fc 9, 54, 748; demo2 fc 382,
  396, 768, 955; demo3 fc 834). The spots are untraced, likely code generation
  (gcc 12 versus id's DJGPP gcc) rather than source. Chocolate matches 1.08 there.
- **WinQuake-only paths (b)**: `_WIN32` Host_Init order (IN_Init after CL_Init,
  sound through the vid/sys layer); MGL/DIB presentation and an 8-bit GDI palette,
  where DOS VGA writes `pal >> 2` to the 6-bit DAC (display only, `vid.buffer` is
  unaffected); QueryPerformanceCounter timing (no effect under timedemo); MS CRT
  `rand()` (15-bit) instead of the DJGPP routine; `#pragma optimize` around
  RotatePointAroundVector. On x86, WinQuake ran the same asm renderer and the same
  FPU control words (sys_wina.s) as DOS; non-x86 and dedicated builds left them empty.
- **Port changes in Chocolate (c)**: the C renderer only (no id386), so no
  D_DrawSpans16 and none of the asm rounding or ordering; empty
  Sys_Low/HighFPPrecision; the `320.0f/240.0f` aspect constant; glibc `rand()`;
  SSE floats instead of x87 extended registers in client and view math.
- **Platform effects (d)**: asm versus C (spans16, polyset, alias clip, edge
  emit, leading-edge sort, alias transform, z spans); the x87 control word (chop
  and 24-bit inside R_RenderView, 64-bit and nearest outside, ceil inside
  R_EmitEdge) versus SSE; DJGPP 2.0x rand (1.08) versus DJGPP 2.05 rand (1.09
  builds) versus glibc. 32 versus 64 bit made no difference once these were fixed.

## Behaviour changes outside demo playback

These follow DOS and also change normal play, flagged for review:

- rand() is never seeded, as on DOS, so every run gets the same sequence.
- World surfaces use 16-pixel subdivision (`d_subdiv16 1` already defaulted on).
- Rendering uses round-toward-zero (and round-up in R_EmitEdge) through
  `fesetround`. GCC keeps the floating-point operations in order around these
  calls, and `-frounding-math` gives identical results, but no build flag
  guarantees the ordering. MSVC needs `/fp:strict` or `fenv_access` to honour it.
- Server physics and progs builtins use the double-evaluated AngleVectors and
  VectorNormalize. DOS also ran them at extended precision, but the oracle cannot
  check them.
- parity/dlight-108 adds `cl_dlight108`. Set to 1, lights stack the way 1.08 did;
  the default 0 keeps 1.09's reuse. The oracle sets it to 1.
