/*
 * Copyright (C) 1996-1997 Id Software, Inc.
 * Copyright (C) Henrique Barateli, <henriquejb194@gmail.com>, et al.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 */
// d_scan.c
//
// Portable C scan-level rasterization code, all pixel depths.


#include "d_local.h"
#include "r_local.h"


byte *r_turb_pbase, *r_turb_pdest;
fixed16_t r_turb_s, r_turb_t, r_turb_sstep, r_turb_tstep;
i32* r_turb_turb;
i32 r_turb_spancount;

void D_DrawTurbulent8Span(void);


/*
=============
D_WarpScreen

// this performs a slight compression of the screen at the same time as
// the sine warp, to keep the edges from wrapping
=============
*/
void D_WarpScreen(void) {
    i32 w, h;
    i32 u, v;
    byte* dest;
    i32* turb;
    i32* col;
    byte** row;
    byte* rowptr[MAXHEIGHT + (AMP2 * 2)];
    i32 column[MAXWIDTH + (AMP2 * 2)];
    float wratio, hratio;

    w = r_refdef.vrect.width;
    h = r_refdef.vrect.height;

    wratio = w / (float) scr_vrect.width;
    hratio = h / (float) scr_vrect.height;

    for (v = 0; v < scr_vrect.height + AMP2 * 2; v++) {
        rowptr[v] =
            d_viewbuffer + (r_refdef.vrect.y * screenwidth) +
            (screenwidth * (i32) ((float) v * hratio * h / (h + AMP2 * 2)));
    }

    for (u = 0; u < scr_vrect.width + AMP2 * 2; u++) {
        column[u] =
            r_refdef.vrect.x + (i32) ((float) u * wratio * w / (w + AMP2 * 2));
    }

    turb = intsintable + ((i32) (cl.time * SPEED) & (CYCLE - 1));
    dest = vid.buffer + scr_vrect.y * vid.width + scr_vrect.x;

    for (v = 0; v < scr_vrect.height; v++, dest += vid.width) {
        col = &column[turb[v]];
        row = &rowptr[v];

        for (u = 0; u < scr_vrect.width; u += 4) {
            dest[u + 0] = row[turb[u + 0]][col[u + 0]];
            dest[u + 1] = row[turb[u + 1]][col[u + 1]];
            dest[u + 2] = row[turb[u + 2]][col[u + 2]];
            dest[u + 3] = row[turb[u + 3]][col[u + 3]];
        }
    }
}

/*
=============
D_DrawTurbulent8Span
=============
*/
void D_DrawTurbulent8Span(void) {
    i32 sturb, tturb;

    do {
        sturb =
            ((r_turb_s + r_turb_turb[(r_turb_t >> 16) & (CYCLE - 1)]) >> 16) &
            63;
        tturb =
            ((r_turb_t + r_turb_turb[(r_turb_s >> 16) & (CYCLE - 1)]) >> 16) &
            63;
        *r_turb_pdest++ = *(r_turb_pbase + (tturb << 6) + sturb);
        r_turb_s += r_turb_sstep;
        r_turb_t += r_turb_tstep;
    } while (--r_turb_spancount > 0);
}

/*
=============
Turbulent8
=============
*/
void Turbulent8(espan_t* pspan) {
    i32 count;
    fixed16_t snext, tnext;
    float sdivz, tdivz, zi, z, du, dv, spancountminus1;
    float sdivz16stepu, tdivz16stepu, zi16stepu;

    r_turb_turb = sintable + ((i32) (cl.time * SPEED) & (CYCLE - 1));

    r_turb_sstep = 0; // keep compiler happy
    r_turb_tstep = 0; // ditto

    r_turb_pbase = (byte*) cacheblock;

    sdivz16stepu = d_sdivzstepu * 16;
    tdivz16stepu = d_tdivzstepu * 16;
    zi16stepu = d_zistepu * 16;

    do {
        r_turb_pdest = (byte*) ((byte*) d_viewbuffer + (screenwidth * pspan->v) + pspan->u);

        count = pspan->count;

        // calculate the initial s/z, t/z, 1/z, s, and t and clamp
        du = (float) pspan->u;
        dv = (float) pspan->v;

        sdivz = d_sdivzorigin + dv * d_sdivzstepv + du * d_sdivzstepu;
        tdivz = d_tdivzorigin + dv * d_tdivzstepv + du * d_tdivzstepu;
        zi = d_ziorigin + dv * d_zistepv + du * d_zistepu;
        z = (float) 0x10000 / zi; // prescale to 16.16 fixed-point

        r_turb_s = (i32) (sdivz * z) + sadjust;
        if (r_turb_s > bbextents)
            r_turb_s = bbextents;
        else if (r_turb_s < 0)
            r_turb_s = 0;

        r_turb_t = (i32) (tdivz * z) + tadjust;
        if (r_turb_t > bbextentt)
            r_turb_t = bbextentt;
        else if (r_turb_t < 0)
            r_turb_t = 0;

        do {
            // calculate s and t at the far end of the span
            if (count >= 16)
                r_turb_spancount = 16;
            else
                r_turb_spancount = count;

            count -= r_turb_spancount;

            if (count) {
                // calculate s/z, t/z, zi->fixed s and t at far end of span,
                // calculate s and t steps across span by shifting
                sdivz += sdivz16stepu;
                tdivz += tdivz16stepu;
                zi += zi16stepu;
                z = (float) 0x10000 / zi; // prescale to 16.16 fixed-point

                snext = (i32) (sdivz * z) + sadjust;
                if (snext > bbextents)
                    snext = bbextents;
                else if (snext < 16)
                    snext = 16; // prevent round-off error on <0 steps from
                        //  from causing overstepping & running off the
                        //  edge of the texture

                tnext = (i32) (tdivz * z) + tadjust;
                if (tnext > bbextentt)
                    tnext = bbextentt;
                else if (tnext < 16)
                    tnext = 16; // guard against round-off error on <0 steps

                r_turb_sstep = (snext - r_turb_s) >> 4;
                r_turb_tstep = (tnext - r_turb_t) >> 4;
            } else {
                // calculate s/z, t/z, zi->fixed s and t at last pixel in span (so
                // can't step off polygon), clamp, calculate s and t steps across
                // span by division, biasing steps low so we don't run off the
                // texture
                spancountminus1 = (float) (r_turb_spancount - 1);
                sdivz += d_sdivzstepu * spancountminus1;
                tdivz += d_tdivzstepu * spancountminus1;
                zi += d_zistepu * spancountminus1;
                z = (float) 0x10000 / zi; // prescale to 16.16 fixed-point
                snext = (i32) (sdivz * z) + sadjust;
                if (snext > bbextents)
                    snext = bbextents;
                else if (snext < 16)
                    snext = 16; // prevent round-off error on <0 steps from
                        //  from causing overstepping & running off the
                        //  edge of the texture

                tnext = (i32) (tdivz * z) + tadjust;
                if (tnext > bbextentt)
                    tnext = bbextentt;
                else if (tnext < 16)
                    tnext = 16; // guard against round-off error on <0 steps

                if (r_turb_spancount > 1) {
                    r_turb_sstep = (snext - r_turb_s) / (r_turb_spancount - 1);
                    r_turb_tstep = (tnext - r_turb_t) / (r_turb_spancount - 1);
                }
            }

            r_turb_s = r_turb_s & ((CYCLE << 16) - 1);
            r_turb_t = r_turb_t & ((CYCLE << 16) - 1);

            D_DrawTurbulent8Span();

            r_turb_s = snext;
            r_turb_t = tnext;

        } while (count > 0);

    } while ((pspan = pspan->pnext) != NULL);
}

/*
=============
D_DrawSpans16

Bit-exact C port of the DOS asm d_draw16.s (16-pixel subdivision): steps carry
32-bit texture fractions (tstep = d << 12), the last segment uses reciprocal
multiplies, low clamp is 4096, s/z and t/z are summed as (du*a + dv*b) + origin.
=============
*/
static const i32 recip16[14] = {0x40000000, 0x2aaaaaaa, 0x20000000, 0x19999999, 0x15555555,
                                0x12492492, 0x10000000, 0xe38e38e,  0xccccccc,  0xba2e8ba,
                                0xaaaaaaa,  0x9d89d89,  0x9249249,  0x8888888};

void D_DrawSpans16(espan_t* pspan) {
    i32 count, spancount, advb, adve;
    byte *pbase, *pdest, *psrc;
    fixed16_t s, t, snext, tnext, ds, dt;
    u32 sfrac, tfrac, sstep32, tstep32;
    float sdivz, tdivz, zi, z, du, dv, scm1, a, b;
    float sdivz16stepu, tdivz16stepu, zi16stepu;

    pbase = (byte*) cacheblock;
    sdivz16stepu = d_sdivzstepu * 16;
    tdivz16stepu = d_tdivzstepu * 16;
    zi16stepu = d_zistepu * 16;

    do {
        pdest = (byte*) d_viewbuffer + (screenwidth * pspan->v) + pspan->u;
        count = pspan->count;
        du = (float) pspan->u;
        dv = (float) pspan->v;

        a = du * d_sdivzstepu; b = dv * d_sdivzstepv; a += b; sdivz = a + d_sdivzorigin;
        a = dv * d_tdivzstepv; b = du * d_tdivzstepu; a += b; tdivz = a + d_tdivzorigin;
        a = dv * d_zistepv; b = du * d_zistepu; a += b; zi = a + d_ziorigin;
        z = (float) 0x10000 / zi;

        s = (i32) (sdivz * z) + sadjust;
        if (s > bbextents) s = bbextents; else if (s < 0) s = 0;
        t = (i32) (tdivz * z) + tadjust;
        if (t > bbextentt) t = bbextentt; else if (t < 0) t = 0;

        sfrac = (u32) s << 16;
        tfrac = (u32) t << 16;
        psrc = pbase + (s >> 16) + (t >> 16) * cachewidth;

        do {
            spancount = count >= 16 ? 16 : count;
            count -= spancount;
            snext = tnext = 0;
            sstep32 = tstep32 = 0;
            advb = 0;

            if (count) {
                sdivz += sdivz16stepu; tdivz += tdivz16stepu; zi += zi16stepu;
                z = (float) 0x10000 / zi;
                snext = (i32) (sdivz * z) + sadjust;
                if (snext < 4096) snext = 4096; else if (snext > bbextents) snext = bbextents;
                tnext = (i32) (tdivz * z) + tadjust;
                if (tnext < 4096) tnext = 4096; else if (tnext > bbextentt) tnext = bbextentt;
                ds = snext - s; dt = tnext - t;
                sstep32 = (u32) ds << 12;
                tstep32 = (u32) dt << 12;
                advb = (dt >> 20) * cachewidth + (ds >> 20);
            } else if (spancount > 1) {
                scm1 = (float) (spancount - 1);
                sdivz += d_sdivzstepu * scm1;
                tdivz += d_tdivzstepu * scm1;
                zi += d_zistepu * scm1;
                z = (float) 0x10000 / zi;
                snext = (i32) (sdivz * z) + sadjust;
                if (snext < 4096) snext = 4096; else if (snext > bbextents) snext = bbextents;
                tnext = (i32) (tdivz * z) + tadjust;
                if (tnext < 4096) tnext = 4096; else if (tnext > bbextentt) tnext = bbextentt;
                ds = snext - s; dt = tnext - t;
                if (spancount > 2) {
                    ds = (i32) (((i64) (i32) ((u32) ds << 1) * recip16[spancount - 3]) >> 32);
                    dt = (i32) (((i64) (i32) ((u32) dt << 1) * recip16[spancount - 3]) >> 32);
                }
                sstep32 = (u32) ds << 16;
                tstep32 = (u32) dt << 16;
                advb = (dt >> 16) * cachewidth + (ds >> 16);
            }
            adve = advb + cachewidth;

            while (spancount-- > 0) {
                *pdest++ = *psrc;
                tfrac += tstep32;
                psrc += (tfrac < tstep32) ? adve : advb;
                sfrac += sstep32;
                psrc += (sfrac < sstep32);
            }
            s = snext;
            t = tnext;
        } while (count > 0);
    } while ((pspan = pspan->pnext) != NULL);
}

/*
=============
D_DrawSpans8
=============
*/
void D_DrawSpans8(espan_t* pspan) {
    i32 count, spancount;
    byte *pbase, *pdest;
    fixed16_t s, t, snext, tnext, sstep, tstep;
    float sdivz, tdivz, zi, z, du, dv, spancountminus1;
    float sdivz8stepu, tdivz8stepu, zi8stepu;

    sstep = 0; // keep compiler happy
    tstep = 0; // ditto

    pbase = (byte*) cacheblock;

    sdivz8stepu = d_sdivzstepu * 8;
    tdivz8stepu = d_tdivzstepu * 8;
    zi8stepu = d_zistepu * 8;

    do {
        pdest = (byte*) ((byte*) d_viewbuffer + (screenwidth * pspan->v) + pspan->u);

        count = pspan->count;

        // calculate the initial s/z, t/z, 1/z, s, and t and clamp
        du = (float) pspan->u;
        dv = (float) pspan->v;

        sdivz = d_sdivzorigin + dv * d_sdivzstepv + du * d_sdivzstepu;
        tdivz = d_tdivzorigin + dv * d_tdivzstepv + du * d_tdivzstepu;
        zi = d_ziorigin + dv * d_zistepv + du * d_zistepu;
        z = (float) 0x10000 / zi; // prescale to 16.16 fixed-point

        s = (i32) (sdivz * z) + sadjust;
        if (s > bbextents)
            s = bbextents;
        else if (s < 0)
            s = 0;

        t = (i32) (tdivz * z) + tadjust;
        if (t > bbextentt)
            t = bbextentt;
        else if (t < 0)
            t = 0;

        do {
            // calculate s and t at the far end of the span
            if (count >= 8)
                spancount = 8;
            else
                spancount = count;

            count -= spancount;

            if (count) {
                // calculate s/z, t/z, zi->fixed s and t at far end of span,
                // calculate s and t steps across span by shifting
                sdivz += sdivz8stepu;
                tdivz += tdivz8stepu;
                zi += zi8stepu;
                z = (float) 0x10000 / zi; // prescale to 16.16 fixed-point

                snext = (i32) (sdivz * z) + sadjust;
                if (snext > bbextents)
                    snext = bbextents;
                else if (snext < 8)
                    snext = 8; // prevent round-off error on <0 steps from
                        //  from causing overstepping & running off the
                        //  edge of the texture

                tnext = (i32) (tdivz * z) + tadjust;
                if (tnext > bbextentt)
                    tnext = bbextentt;
                else if (tnext < 8)
                    tnext = 8; // guard against round-off error on <0 steps

                sstep = (snext - s) >> 3;
                tstep = (tnext - t) >> 3;
            } else {
                // calculate s/z, t/z, zi->fixed s and t at last pixel in span (so
                // can't step off polygon), clamp, calculate s and t steps across
                // span by division, biasing steps low so we don't run off the
                // texture
                spancountminus1 = (float) (spancount - 1);
                sdivz += d_sdivzstepu * spancountminus1;
                tdivz += d_tdivzstepu * spancountminus1;
                zi += d_zistepu * spancountminus1;
                z = (float) 0x10000 / zi; // prescale to 16.16 fixed-point
                snext = (i32) (sdivz * z) + sadjust;
                if (snext > bbextents)
                    snext = bbextents;
                else if (snext < 8)
                    snext = 8; // prevent round-off error on <0 steps from
                        //  from causing overstepping & running off the
                        //  edge of the texture

                tnext = (i32) (tdivz * z) + tadjust;
                if (tnext > bbextentt)
                    tnext = bbextentt;
                else if (tnext < 8)
                    tnext = 8; // guard against round-off error on <0 steps

                if (spancount > 1) {
                    sstep = (snext - s) / (spancount - 1);
                    tstep = (tnext - t) / (spancount - 1);
                }
            }

            do {
                *pdest++ = *(pbase + (s >> 16) + (t >> 16) * cachewidth);
                s += sstep;
                t += tstep;
            } while (--spancount > 0);

            s = snext;
            t = tnext;

        } while (count > 0);

    } while ((pspan = pspan->pnext) != NULL);
}

/*
=============
D_DrawZSpans
=============
*/
void D_DrawZSpans(espan_t* pspan) {
    i32 count, doublecount, izistep;
    i32 izi;
    i16* pdest;
    u32 ltemp;
    float zi;
    float du, dv;

    // FIXME: check for clamping/range problems
    // we count on FP exceptions being turned off to avoid range problems
    izistep = (i32) (d_zistepu * 2147483648.0f);

    do {
        pdest = d_pzbuffer + (d_zwidth * pspan->v) + pspan->u;

        count = pspan->count;

        // calculate the initial 1/z
        du = (float) pspan->u;
        dv = (float) pspan->v;

        // DOS asm (d_draw.s) sums (u*stepu + origin) + v*stepv in single
        // precision and flattens spans nearer than 2 units (1/z > 0.5) to
        // 0x4000, which the C version lacks (it overflows instead). The asm
        // keeps the step in a register it zeroes there, so the surface's
        // remaining spans are flat too.
        zi = (du * d_zistepu + d_ziorigin) + dv * d_zistepv;
        if (zi > 0.5f) {
            izi = 0x40000000;
            izistep = 0;
        } else {
            izi = (i32) (zi * 2147483648.0f);
        }

        if ((intptr_t) pdest & 0x02) {
            *pdest++ = (i16) (izi >> 16);
            izi += izistep;
            count--;
        }

        if ((doublecount = count >> 1) > 0) {
            do {
                ltemp = izi >> 16;
                izi += izistep;
                ltemp |= izi & 0xFFFF0000;
                izi += izistep;
                *(i32*) pdest = ltemp;
                pdest += 2;
            } while (--doublecount > 0);
        }

        if (count & 1)
            *pdest = (i16) (izi >> 16);

    } while ((pspan = pspan->pnext) != NULL);
}
