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
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include "gfx.h"
#include "mcrs.h"



PACK(struct tga_header {
    uint8_t  idlength;
    uint8_t  colourmaptype;
    uint8_t  datatypecode;
    uint16_t colourmaporigin;
    uint16_t colourmaplength;
    uint8_t  colourmapdepth;
    uint16_t x_origin;
    uint16_t y_origin;
    uint16_t width;
    uint16_t height;
    uint8_t  bitsperpixel;
    uint8_t  imagedescriptor;
});


void gfx_tga_merge_bytes(gfx_t *gfx, int n, uint8_t *px, int bytes)
{
    int x = n % gfx->width;
    int y = gfx->height - 1 - n / gfx->width;

    int v = y * gfx->width + x;
    if (bytes == 4) {
        gfx->pixels[v * 4 + 2] = px[2];
        gfx->pixels[v * 4 + 1] = px[1];
        gfx->pixels[v * 4 + 0] = px[0];
        gfx->pixels[v * 4 + 3] = px[3];
    } else if (bytes == 3) {
        gfx->pixels[v * 4 + 2] = px[2];
        gfx->pixels[v * 4 + 1] = px[1];
        gfx->pixels[v * 4 + 0] = px[0];
        gfx->pixels[v * 4 + 3] = 255;
    } else if (bytes == 2) {
        gfx->pixels[v * 4 + 2] = (px[1] & 0x7c) << 1;
        gfx->pixels[v * 4 + 1] = ((px[1] & 0x03) << 6) | ((px[0] & 0xe0) >> 2);
        gfx->pixels[v * 4 + 0] = (px[0] & 0x1f) << 3;
        gfx->pixels[v * 4 + 3] = (px[1] & 0x80);
    } else if (bytes == 1) {
        gfx->pixels[v * 4 + 2] = (px[0] & 0xe0);
        gfx->pixels[v * 4 + 1] = (px[0] & 0x1c) << 3;
        gfx->pixels[v * 4 + 0] = (px[0] & 0x3) << 6;
        gfx->pixels[v * 4 + 3] = 255;
    }
}

void gfx_tga_merge_gray(gfx_t *gfx, int n, uint8_t px)
{
    int x = n % gfx->width;
    int y = gfx->height - 1 - n / gfx->width;

    int v = y * gfx->width + x;
    gfx->pixels[v * 4 + 2] = px;
    gfx->pixels[v * 4 + 1] = px;
    gfx->pixels[v * 4 + 0] = px;
    gfx->pixels[v * 4 + 3] = 255;
}

static inline int gfx_error(const char *str)
{
    fputs(str, stderr);
    return -1;
}

int gfx_tga_read_uncompressed(gfx_t *gfx, int fd, int bytesGrp)
{
    int n = 0;
    uint8_t px[5];
    while (n < gfx->width * gfx->height) {
        if (read(fd, px, bytesGrp) != bytesGrp)
            return gfx_error("Unexpected end of file\n");
        gfx_tga_merge_bytes(gfx, n++, px, bytesGrp);
    }
    return 0;
}

int gfx_tga_read_uncompressed_grey(gfx_t *gfx, int fd)
{
    int n = 0;
    uint8_t px[5];
    while (n < gfx->width * gfx->height) {
        if (read(fd, px, 1) != 1)
            return gfx_error("Unexpected end of file\n");

        gfx_tga_merge_gray(gfx, n++, px[0]);
    }
    return 0;
}

int gfx_tga_read_compressed(gfx_t *gfx, int fd, int bytesGrp, bool gray)
{
    int n = 0;
    int total = gfx->width * gfx->height;
    uint8_t px[4];
    uint8_t chunk;
    while (n < total) {
        if (read(fd, &chunk, 1) != 1)
            return gfx_error("Unexpected end of file\n");

        int i, count = (chunk & 0x7f) + 1;
        for (i = 0; i < count && n < total; i++) {
            /* RLE chunk repeats a single pixel */
            if ((i == 0 || (chunk & 0x80) == 0) && read(fd, px, bytesGrp) != bytesGrp)
                return gfx_error("Unexpected end of file\n");
            if (gray)
                gfx_tga_merge_gray(gfx, n++, px[0]);
            else
                gfx_tga_merge_bytes(gfx, n++, px, bytesGrp);
        }
    }
    return 0;
}


/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */


int gfx_load_image_tga(gfx_t *gfx, int fd)
{
    struct tga_header head;
    if (read(fd, &head, sizeof(head)) != sizeof(head))
        return -1;

    /* What can we handle */
    if (head.colourmaptype != 0 && head.colourmaptype != 1)
        return gfx_error("Can only handle colour map types of 0 and 1\n");

    /* Skip over unnecessary stuff */
    int skipover = head.idlength + head.colourmaptype * head.colourmaplength * ((head.colourmapdepth + 7) / 8);
    // fprintf(stderr,"Skip over %d bytes\n",skipover);
    lseek(fd, skipover, SEEK_CUR);

    /* Read the image */
    int bytesGrp = head.bitsperpixel / 8;
    if (bytesGrp < 1 || bytesGrp > 4)
        return gfx_error("Can only handle 8, 16, 24 or 32 bits per pixel\n");
    if (head.width == 0 || head.width > 16383 || head.height == 0 || head.height > 16383)
        return gfx_error("Bad size of image\n");

    gfx_resize(gfx, head.width, head.height);
    if (gfx_map(gfx) == NULL)
        return -1;

    if (head.datatypecode == 2)
        return gfx_tga_read_uncompressed(gfx, fd, bytesGrp);

    else if (head.datatypecode == 3 && head.bitsperpixel == 8)
        return gfx_tga_read_uncompressed_grey(gfx, fd);

    else if (head.datatypecode == 10)
        return gfx_tga_read_compressed(gfx, fd, bytesGrp, false);

    else if (head.datatypecode == 11 && head.bitsperpixel == 8)
        return gfx_tga_read_compressed(gfx, fd, 1, true);

    else
        return gfx_error("Unsupported type of TGA image\n");
    return -1;
}

int gfx_save_image_tga(gfx_t *gfx, int fd)
{
    // struct tga_header head;
    gfx_map(gfx);

    // memset(&head, 0, sizeof(head));
    // head.magic = 0x4d42;
    // head.offset = sizeof(head);
    // head.hsize = sizeof(head) - 0xE;
    // head.width = gfx->width;
    // head.height = gfx->height;
    // head.planes = 1;

    // if (mode == GFX_FRMT_BMP24) {
    //     head.bitsperpx = 24;
    //     head.isize = gfx->width * 3 * gfx->height;
    // }
    // else if (mode == GFX_FRMT_BMP32) {
    //     head.bitsperpx = 32;
    //     head.isize = ALIGN_UP(gfx->width * 4 * gfx->height, 4);
    // }

    // head.fsize = sizeof(head) + head.isize;

    // lseek(fd, 0, SEEK_SET);
    // if (write(fd, &head, sizeof(head)) != sizeof(head))
    //     return -1;

    // lseek(fd, head.offset, SEEK_SET);
    // if (mode == GFX_FRMT_BMP24)
    //     return gfx_write_bmp24(gfx, fd);
    // if (mode == GFX_FRMT_BMP32)
    //     return gfx_write_bmp32(gfx, fd);

    return -1;
}
