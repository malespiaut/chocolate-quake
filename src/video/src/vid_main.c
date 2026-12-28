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


#include "vid.h"
#include "sys.h"
#include "vid_buffers.h"
#include "vid_modes.h"
#include "vid_window.h"
#include <SDL.h>
#ifdef FRAMEDUMP
#include "client.h"
#include "host.h"
#include "render.h"
#include <stdio.h>
#endif


//
// global video state
//
viddef_t vid;
static qboolean vid_initialized = false;

static byte backingbuf[48 * 24];


void VID_Init(const byte* palette) {
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        Sys_Error("Failed to initialize video: %s", SDL_GetError());
    }
    VID_InitWindow();
    VID_InitModes();
    VID_SetPalette(palette);
    vid_initialized = true;
}

void VID_Shutdown(void) {
    if (!vid_initialized) {
        return;
    }
    VID_ShutdownWindow();
    VID_FreeBuffers();
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    vid_initialized = false;
}

#ifdef FRAMEDUMP
static void VID_WriteFrameDump(FILE* f, FILE* rng, u32 seq) {
    u32 w = vid.width;
    u32 h = vid.height;
    double time = cl.time;
    fwrite("QFRM", 1, 4, f);
    fwrite(&seq, 4, 1, f);
    fwrite(&host_framecount, 4, 1, f);
    fwrite(&w, 4, 1, f);
    fwrite(&h, 4, 1, f);
    fwrite(&time, 8, 1, f);
    fwrite(r_refdef.vieworg, 4, 3, f);
    fwrite(r_refdef.viewangles, 4, 3, f);
    fwrite(vid_rawpalette, 1, sizeof(vid_rawpalette), f);
    fwrite(vid.buffer, 1, w * h, f); // stride == width in this port
    fprintf(rng, "%u %016llx\n", seq, (unsigned long long) q_rand_next);
}

//
// Debug-only: "-framedump <file>" writes one QFRM record per VID_Update
// while a timedemo runs; CL_FinishTimeDemo then quits. Format: tools/parity/README.md.
// shortcut: assumes a little-endian host, like the record format.
//
static void VID_FrameDump(void) {
    static FILE* f;
    static FILE* rng;
    static u32 seq;
    if (!f) {
        i32 i = COM_CheckParm("-framedump");
        if (!i || i >= com_argc - 1 || !cls.timedemo) {
            return;
        }
        f = fopen(com_argv[i + 1], "wb");
        rng = fopen(va("%s.rng", com_argv[i + 1]), "w");
        if (!f || !rng) {
            Sys_Error("Couldn't open %s", com_argv[i + 1]);
        }
        fprintf(rng, "timedemo_end %016llx\n", (unsigned long long) q_rand_next);
    }
    if (cls.timedemo) {
        VID_WriteFrameDump(f, rng, seq++);
    }
}
#endif

void VID_Update(vrect_t* rects) {
#ifdef FRAMEDUMP
    VID_FrameDump();
#endif
    VID_UpdateWindow(rects);
    VID_UpdateModes();
}

void D_BeginDirectRect(i32 x, i32 y, byte* pbitmap, i32 width, i32 height) {
    if (!vid_initialized) {
        return;
    }

    i32 repshift = (vid.aspect > 1.5f) ? 1 : 0;
    i32 reps = 1 << repshift;

    VID_LockBuffer();
    for (i32 i = 0; i < (height << repshift); i += reps) {
        for (i32 j = 0; j < reps; j++) {
            i32 spot_y = (y << repshift) + i + j;
            u32 spot = x + (spot_y * vid.width);

            // Save so later we can restore it.
            byte* dst = &backingbuf[(i + j) * 24];
            const byte* src = &vid.buffer[spot];
            Q_memcpy(dst, src, width);

            dst = &vid.buffer[spot];
            src = &pbitmap[(i >> repshift) * width];
            Q_memcpy(dst, src, width);
        }
    }
    VID_UnlockBuffer();

    vrect_t rect = {
        .x = x,
        .y = y,
        .width = width,
        .height = height << repshift,
    };
    VID_Update(&rect);
}

void D_EndDirectRect(i32 x, i32 y, i32 width, i32 height) {
    if (!vid_initialized) {
        return;
    }

    i32 repshift = (vid.aspect > 1.5f) ? 1 : 0;
    i32 reps = 1 << repshift;

    VID_LockBuffer();
    for (i32 i = 0; i < (height << repshift); i += reps) {
        for (i32 j = 0; j < reps; j++) {
            i32 spot_y = (y << repshift) + i + j;
            u32 spot = x + (spot_y * vid.width);

            // Restore from backup buffer.
            byte* dst = &vid.buffer[spot];
            const byte* src = &backingbuf[(i + j) * 24];

            Q_memcpy(dst, src, width);
        }
    }
    VID_UnlockBuffer();

    vrect_t rect = {
        .x = x,
        .y = y,
        .width = width,
        .height = height << repshift,
    };
    VID_Update(&rect);
}
