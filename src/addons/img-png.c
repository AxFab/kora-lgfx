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
#include <unistd.h>
#include <png.h>
#include "gfx.h"


#ifndef __USE_PNG
# error Compiling png addon, but forgot to define __USE_PNG
#endif

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

int gfx_png_error_ptr;

void gfx_png_error_fn(png_structp png_ptr, png_const_charp png_charp)
{
    ((void)png_charp);
    // This function must not return
    longjmp(png_jmpbuf(png_ptr), 1);
}

void gfx_png_warning_fn(png_structp png_ptr, png_const_charp png_charp)
{
    ((void)png_ptr);
    ((void)png_charp);
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

int gfx_load_image_png(gfx_t *gfx, int fd)
{
    uint8_t sig[16];
    if (read(fd, sig, 16) != 16)
        return -1;
    if (png_sig_cmp(sig, 0, 16) != 0)
        return -1;

    png_structp png_ptr = png_create_read_struct
                          (PNG_LIBPNG_VER_STRING, (png_voidp)&gfx_png_error_ptr,
                           gfx_png_error_fn, (png_error_ptr)gfx_png_warning_fn);

    if (!png_ptr)
        return -1;

    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) {
        png_destroy_read_struct(&png_ptr,
                                (png_infopp)NULL, (png_infopp)NULL);
        return -1;
    }

    lseek(fd, 0, SEEK_SET);
    // Use a copy of fd, as fclose() closes it
    FILE *fp = fdopen(dup(fd), "rb");
    png_bytep *volatile row_ptrs = NULL;
    if (fp == NULL || setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)NULL);
        free((void *)row_ptrs);
        if (fp != NULL)
            fclose(fp);
        return -1;
    }

    png_init_io(png_ptr, fp);
    png_read_info(png_ptr, info_ptr);

    // Any format is converted into ARGB, 8 bits by color
    png_set_expand(png_ptr); // Palette, transparency and grays under 8 bits
    png_set_strip_16(png_ptr);
    png_set_gray_to_rgb(png_ptr);
    png_set_filler(png_ptr, 0xff, PNG_FILLER_AFTER);
    png_set_bgr(png_ptr);
    png_set_interlace_handling(png_ptr);
    png_read_update_info(png_ptr, info_ptr);

    gfx->width = png_get_image_width(png_ptr, info_ptr);
    gfx->height = png_get_image_height(png_ptr, info_ptr);
    gfx->pitch = gfx->width * 4;
    row_ptrs = malloc(gfx->height * sizeof(png_bytep));
    if (row_ptrs == NULL || gfx_map(gfx) == NULL || png_get_rowbytes(png_ptr, info_ptr) != (size_t)gfx->pitch)
        png_error(png_ptr, "Unable to read this image");

    for (int i = 0; i < gfx->height; ++i)
        row_ptrs[i] = &gfx->pixels[i * gfx->pitch];
    png_read_image(png_ptr, row_ptrs);

    png_destroy_read_struct(&png_ptr, &info_ptr, (png_infopp)NULL);
    free((void *)row_ptrs);
    fclose(fp);
    return 0;
}

int gfx_save_image_png(gfx_t *gfx, int fd)
{
    ((void)gfx);
    ((void)fd);
    return -1;
}
