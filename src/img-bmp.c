/*
 *      This file is part of the KoraOS project.
 *  Copyright (C) 2015-2021  <Fabien Bavent>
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
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include "gfx.h"
#include "mcrs.h"


PACK(struct bmp_header {
    uint16_t magic;
    uint32_t fsize;
    uint32_t reserved;
    uint32_t offset;
    uint32_t hsize;
    int32_t width;
    int32_t height;
    uint16_t planes;
    uint16_t bitsperpx;
    uint32_t compression;
    uint32_t isize;
    uint32_t xresol;
    uint32_t yresol;
    uint32_t colors;
    uint32_t important;
});

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

/* Convert a pixel, only the format 32 bits holds the transparency */
static uint32_t gfx_bmp_color(const uint8_t *row, int x, int bitsperpx, const uint32_t *palette)
{
    if (bitsperpx == 8)
        return 0xff000000 | palette[row[x]];
    if (bitsperpx == 24)
        return GFX_ARGB(0xff, row[x * 3 + 2], row[x * 3 + 1], row[x * 3]);
    if (bitsperpx == 32)
        return ((const uint32_t *)row)[x];
    // Without compression 16 bits is also 5 bits by color
    int c = row[x * 2] | (row[x * 2 + 1] << 8);
    int r = (c >> 10) & 0x1f;
    int g = (c >> 5) & 0x1f;
    int b = c & 0x1f;
    return GFX_ARGB(0xff, (r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2));
}

static int gfx_read_bmp(gfx_t *gfx, int fd, int bitsperpx, const uint32_t *palette, bool top_down)
{
    int x, y, i;
    // Each row is aligned on 4 bytes
    int lg = ALIGN_UP(gfx->width * ((bitsperpx + 7) / 8), 4);
    uint8_t *row = malloc(lg);
    if (row == NULL)
        return -1;
    for (i = 0; i < gfx->height; ++i) {
        if (read(fd, row, lg) != lg) {
            free(row);
            return -1;
        }
        y = top_down ? i : gfx->height - 1 - i;
        for (x = 0; x < gfx->width; ++x)
            gfx->pixels4[y * gfx->width + x] = gfx_bmp_color(row, x, bitsperpx, palette);
    }
    free(row);
    return 0;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static int gfx_write_bmp24(gfx_t *gfx, int fd)
{
    int x, y = gfx->height;
    int r = gfx->width % 4; // Align the 3 bytes pixels
    while (y-- > 0) {
        for (x = 0; x < gfx->width; ++x)
            write(fd, &gfx->pixels4[y * gfx->width + x], 3);
        if (r != 0) {
            x = 0;
            write(fd, &x, r);
        }
    }
    return 0;
}

static int gfx_write_bmp32(gfx_t *gfx, int fd)
{
    int y = gfx->height;
    while (y-- > 0)
        write(fd, &gfx->pixels4[y * gfx->width], gfx->pitch);
    return 0;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

#define GFX_FRMT_BMP24 24
#define GFX_FRMT_BMP32 32

int gfx_load_image_bmp(gfx_t *gfx, int fd)
{
    struct bmp_header head;
    if (read(fd, &head, sizeof(head)) != sizeof(head))
        return -1;
    if (head.magic != 0x4d42)
        return -1;
    if (head.planes != 1 || head.compression != 0)
        return -1;
    if (head.bitsperpx != 8 && head.bitsperpx != 15 && head.bitsperpx != 16 && head.bitsperpx != 24 && head.bitsperpx != 32)
        return -1;
    bool top_down = head.height < 0;
    if (head.width <= 0 || head.width > 16383 || head.height == 0 || head.height > 16383 || head.height < -16383)
        return -1;

    uint32_t palette[256];
    memset(palette, 0, sizeof(palette));
    if (head.bitsperpx == 8) {
        size_t colors = head.colors == 0 || head.colors > 256 ? 256 : head.colors;
        lseek(fd, 0xE + head.hsize, SEEK_SET);
        if (read(fd, palette, colors * 4) != (ssize_t)(colors * 4))
            return -1;
    }

    gfx_resize(gfx, head.width, top_down ? -head.height : head.height);
    if (gfx_map(gfx) == NULL)
        return -1;
    lseek(fd, head.offset, SEEK_SET);
    return gfx_read_bmp(gfx, fd, head.bitsperpx, palette, top_down);
}

int gfx_save_image_bmp(gfx_t *gfx, int fd, int mode)
{
    struct bmp_header head;
    gfx_map(gfx);

    memset(&head, 0, sizeof(head));
    head.magic = 0x4d42;
    head.offset = sizeof(head);
    head.hsize = sizeof(head) - 0xE;
    head.width = gfx->width;
    head.height = gfx->height;
    head.planes = 1;

    if (mode == GFX_FRMT_BMP24) {
        head.bitsperpx = 24;
        head.isize = ALIGN_UP(gfx->width * 3, 4) * gfx->height;
    } else if (mode == GFX_FRMT_BMP32) {
        head.bitsperpx = 32;
        head.isize = ALIGN_UP(gfx->width * 4 * gfx->height, 4);
    }

    head.fsize = sizeof(head) + head.isize;

    lseek(fd, 0, SEEK_SET);
    if (write(fd, &head, sizeof(head)) != sizeof(head)) {
        // fprintf(stderr, "Error persisting image: %d\n", errno);
        return -1;
    }

    lseek(fd, head.offset, SEEK_SET);
    if (mode == GFX_FRMT_BMP24)
        return gfx_write_bmp24(gfx, fd);
    if (mode == GFX_FRMT_BMP32)
        return gfx_write_bmp32(gfx, fd);


    return -1;
}
