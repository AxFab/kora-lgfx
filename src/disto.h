/*
 *      This file is part of the KoraOS project.
 *  Copyright (C) 2015  <Fabien Bavent>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU Affero General Public License as
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU Affero General Public License for more details.
 *
 *  You should have received a copy of the GNU Affero General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 *   - - - - - - - - - - - - - - -
 */
#ifndef _GFX_DISTO_H
#define _GFX_DISTO_H 1

#include "gfx.h"
#include <string.h>

#if defined(__linux__) || defined(__APPLE__)
#  include <strings.h>
#  define stricmp strcasecmp
#endif

extern gfx_ctx_t gfx_ctx_bmp;
extern gfx_ctx_t gfx_ctx_win32;
extern gfx_ctx_t gfx_ctx_x11;
extern gfx_ctx_t gfx_ctx_kora;
extern gfx_ctx_t gfx_ctx_sdl;
extern gfx_ctx_t gfx_ctx_wns;

struct gfx_ctx {
    int (*open)(gfx_t *);
    int (*poll)(gfx_msg_t *); // 0: a message, 1: read the queue or try again, -1: error
    int (*timer)(int delay, int interval);
    int (*seat)(int pid); // Optional, give the seat to a process or leave it (0)
    int (*cursor)(bool show); // Optional, show or hide the pointer of the mouse
    int (*caption)(gfx_t *, const char *title, unsigned icon); // Optional, title of a window
};

int gfx_open_device(gfx_t *gfx, const char *path);


#endif  /* _GFX_DISTO_H */
