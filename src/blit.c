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
#include "gfx.h"
#include <assert.h>
#include <string.h>
#include "mcrs.h"



typedef uint32_t (*gfx_blend_proc_t)(uint32_t low, uint32_t upr);


static void *memcpy32(void *dest, void *src, size_t lg)
{
    assert(IS_ALIGNED(lg, 4));
    assert(IS_ALIGNED((size_t)dest, 4));
    assert(IS_ALIGNED((size_t)src, 4));
    register uint32_t *a = (uint32_t *)src;
    register uint32_t *b = (uint32_t *)dest;
    while (lg > 16) {
        b[0] = a[0];
        b[1] = a[1];
        b[2] = a[2];
        b[3] = a[3];
        lg -= 16;
        a += 4;
        b += 4;
    }
    while (lg > 0) {
        b[0] = a[0];
        lg -= 4;
        a++;
        b++;
    }
    return dest;
}

static void *memset32(void *dest, uint32_t val, size_t lg)
{
    assert(IS_ALIGNED(lg, 4));
    assert(IS_ALIGNED((size_t)dest, 4));
    register uint32_t *a = (uint32_t *)dest;
    while (lg > 16) {
        a[0] = val;
        a[1] = val;
        a[2] = val;
        a[3] = val;
        lg -= 16;
        a += 4;
    }
    while (lg > 0) {
        a[0] = val;
        lg -= 4;
        a++;
    }
    return dest;
}

// -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

uint32_t __selected_color = 0xff0000;

// Mix two colors with transparency
static inline uint32_t gfx_alpha_blend_(uint32_t low, uint32_t upr)
{
    int va = upr >> 24;
    if (va == 0)
        return low;
    if (va == 255)
        return upr;
    int vb = low >> 24;
    if (vb == 0)
        return upr;

    float al = (low >> 24) / 255.0f;
    float au = (upr >> 24) / 255.0f;
    float ar = (1.0f - au) * al;
    float a = (1.0f - (1.0f - au) * (1.0f - al));
    int r = (int)((au * GFX_RED(upr) + ar * GFX_RED(low)) / a);
    int g = (int)((au * GFX_GREEN(upr) + ar * GFX_GREEN(low)) / a);
    int b = (int)((au * GFX_BLUE(upr) + ar * GFX_BLUE(low)) / a);
    return GFX_ARGB((int)(a * 255), r, g, b);
}


// Mix two colors with transparency for the upper color only
static inline uint32_t gfx_upper_alpha_blend_(uint32_t low, uint32_t upr)
{
    int va = upr >> 24;
    if (va == 0)
        return low | 0xff000000;
    if (va == 255)
        return upr | 0xff000000;
    float au = va / 255.0f;
    float ar = 1.0f - au;
    int r = (int)(au * GFX_RED(upr) + ar * GFX_RED(low));
    int g = (int)(au * GFX_GREEN(upr) + ar * GFX_GREEN(low));
    int b = (int)(au * GFX_BLUE(upr) + ar * GFX_BLUE(low));
    return GFX_ARGB(255, r, g, b);
}

static inline uint32_t gfx_selected_blend_(uint32_t low, uint32_t upr)
{
    return (upr & 0xffffff) == __selected_color ? low : upr;
}

LIBAPI uint32_t gfx_alpha_blend(uint32_t low, uint32_t upr)
{
    return gfx_alpha_blend_(low, upr);
}

LIBAPI uint32_t gfx_upper_alpha_blend(uint32_t low, uint32_t upr)
{
    return gfx_upper_alpha_blend_(low, upr);
}

LIBAPI uint32_t gfx_selected_blend(uint32_t low, uint32_t upr)
{
    return gfx_selected_blend_(low, upr);
}

LIBAPI uint32_t gfx_select_color(uint32_t color)
{
    uint32_t val = __selected_color;
    __selected_color = color & 0xffffff;
    return val;
}

// -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

static inline void gfx_blit_generic(uint8_t *pixels, uint8_t *src_pixels,
                                    int dpitch, int spitch, int minx, int maxx, int miny, int maxy, int dx, int dy,
                                    gfx_blend_proc_t blend)
{
    int i, j;
    for (i = miny; i < maxy; ++i) {
        int k0 = i * dpitch;
        int k1 = (i + dy) * spitch;
        for (j = minx; j < maxx; ++j) {
            uint32_t *s = (uint32_t *)&src_pixels[k1 + (j + dx) * 4];
            uint32_t *d = (uint32_t *)&pixels[k0 + j * 4];
            *d = blend(*d, *s);
        }
    }
}

static inline void gfx_fill_generic(uint8_t *pixels, uint32_t color,
                                    int dpitch, int minx, int maxx, int miny, int maxy, gfx_blend_proc_t blend)
{
    int i, j;
    for (i = miny; i < maxy; ++i) {
        int k0 = i * dpitch;
        for (j = minx; j < maxx; ++j) {
            uint32_t *d = (uint32_t *)&pixels[k0 + j * 4];
            *d = blend(*d, color);
        }
    }
}

// -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

LIBAPI void gfx_blit(gfx_t *dst, gfx_t *src, gfx_blend_t mode, const gfx_clip_t *clip, const gfx_clip_t *clip_src)
{
    int i;
    int minx = clip == NULL ? 0 : MAX(0, clip->left);
    int maxx = clip == NULL ? dst->width : MIN(dst->width, clip->right);
    int miny = clip == NULL ? 0 : MAX(0, clip->top);
    int maxy = clip == NULL ? dst->height : MIN(dst->height, clip->bottom);

    // Part of the source to copy
    int sminx = clip_src == NULL ? 0 : MAX(0, clip_src->left);
    int smaxx = clip_src == NULL ? src->width : MIN(src->width, clip_src->right);
    int sminy = clip_src == NULL ? 0 : MAX(0, clip_src->top);
    int smaxy = clip_src == NULL ? src->height : MIN(src->height, clip_src->bottom);

    // Add those to a position on the destination to get the one on the source
    int dx = sminx - (clip == NULL ? 0 : clip->left);
    int dy = sminy - (clip == NULL ? 0 : clip->top);
    maxx = MIN(maxx, smaxx - dx);
    maxy = MIN(maxy, smaxy - dy);

    if (minx >= maxx || miny >= maxy)
        return;

    if (mode == GFX_NOBLEND) {
        for (i = miny; i < maxy; ++i) {
            int k0 = i * dst->pitch;
            int k1 = (i + dy) * src->pitch;
            memcpy32(&dst->pixels[k0 + minx * 4], &src->pixels[k1 + (minx + dx) * 4], (maxx - minx) * 4);
        }
    } else if (mode == GFX_ALPHA_BLEND) {
        gfx_blit_generic(dst->pixels, src->pixels, dst->pitch, src->pitch,
                         minx, maxx, miny, maxy, dx, dy, gfx_alpha_blend);
    } else if (mode == GFX_UPPER_BLEND) {
        gfx_blit_generic(dst->pixels, src->pixels, dst->pitch, src->pitch,
                         minx, maxx, miny, maxy, dx, dy, gfx_upper_alpha_blend);
    } else if (mode == GFX_CLRBLEND) {
        gfx_blit_generic(dst->pixels, src->pixels, dst->pitch, src->pitch,
                         minx, maxx, miny, maxy, dx, dy, gfx_selected_blend);
    }
}

LIBAPI void gfx_fill(gfx_t *dst, uint32_t color, gfx_blend_t mode, const gfx_clip_t *clip)
{

    int i;
    int minx = clip == NULL ? 0 : MAX(0, clip->left);
    int maxx = clip == NULL ? dst->width : MIN(dst->width, clip->right);
    int miny = clip == NULL ? 0 : MAX(0, clip->top);
    int maxy = clip == NULL ? dst->height : MIN(dst->height, clip->bottom);
    if (minx >= maxx || miny >= maxy)
        return;

    if (mode == GFX_NOBLEND) {
        for (i = miny; i < maxy; ++i) {
            int k0 = i * dst->pitch;
            memset32(&dst->pixels[k0 + minx * 4], color, (maxx - minx) * 4);
        }
    } else if (mode == GFX_ALPHA_BLEND) {
        gfx_fill_generic(dst->pixels, color, dst->pitch,
                         minx, maxx, miny, maxy, gfx_alpha_blend);
    } else if (mode == GFX_UPPER_BLEND) {
        gfx_fill_generic(dst->pixels, color, dst->pitch,
                         minx, maxx, miny, maxy, gfx_upper_alpha_blend);
    }
}


#include <math.h>

LIBAPI void gfx_blit_scale(gfx_t *dst, gfx_t *src, gfx_blend_t blend, const gfx_clip_t *clip_dst, const gfx_clip_t *clip_src)
{
    gfx_clip_t dc;
    if (clip_dst)
        dc = *clip_dst;
    else {
        dc.left = 0;
        dc.right = dst->width;
        dc.top = 0;
        dc.bottom = dst->height;
    }
    gfx_clip_t sc;
    if (clip_src)
        sc = *clip_src;
    else {
        sc.left = 0;
        sc.right = src->width;
        sc.top = 0;
        sc.bottom = src->height;
    }

    if (dc.left >= dc.right || dc.top >= dc.bottom || sc.left >= sc.right || sc.top >= sc.bottom)
        return;

    int minx = MAX(0, dc.left);
    int maxx = MIN(dst->width, dc.right);
    int miny = MAX(0, dc.top);
    int maxy = MIN(dst->height, dc.bottom);
    int i, j, s, t;

    float rx = (float)(sc.right - sc.left) / (dc.right - dc.left);
    float ry = (float)(sc.bottom - sc.top) / (dc.bottom - dc.top);

    for (i = miny; i < maxy; ++i) {
        float ny = ry * (i - dc.top);
        float my = ry * (i - dc.top + 1);
        for (j = minx; j < maxx; ++j) {
            uint32_t *D = (uint32_t *)&dst->pixels[i * dst->pitch + j * 4];
            float A = 0;
            float R = 0;
            float G = 0;
            float B = 0;

            float sm = 0;
            float nx = rx * (j - dc.left);
            float mx = rx * (j - dc.left + 1);

            for (t = floor(ny); t < ceil(my); ++t) {
                for (s = floor(nx); s < ceil(mx); ++s) {
                    float r = 1;

                    if (t == floor(ny))
                        r *= 1.0f - (ny - floor(ny));
                    else if (t + 1.f == ceil(my))
                        r *= my - (float)t;

                    if (s == floor(nx))
                        r *= 1.0f - (nx - floor(nx));
                    else if (s + 1.f == ceil(mx))
                        r *= mx - (float)s;

                    int u = sc.left + s;
                    int v = sc.top + t;
                    if (r <= 0 || u < 0 || u >= MIN(sc.right, src->width) || v < 0 || v >= MIN(sc.bottom, src->height))
                        continue;
                    uint32_t V = *(uint32_t *)&src->pixels[v * src->pitch + u * 4];
                    A += GFX_ALPHA(V) * r;
                    R += GFX_RED(V) * r;
                    G += GFX_GREEN(V) * r;
                    B += GFX_BLUE(V) * r;
                    sm += r;
                }
            }

            if (sm <= 0)
                continue;
            uint32_t S = GFX_ARGB((int)(A / sm + 0.5f), (int)(R / sm + 0.5f), (int)(G / sm + 0.5f), (int)(B / sm + 0.5f));
            if (blend == GFX_NOBLEND)
                *D = S;
            else if (blend == GFX_ALPHA_BLEND)
                *D = gfx_alpha_blend_(*D, S);
            else if (blend == GFX_UPPER_BLEND)
                *D = gfx_upper_alpha_blend_(*D, S);
            else if (blend == GFX_CLRBLEND)
                *D = gfx_selected_blend_(*D, S);
        }
    }
}

// void gfx_blit_transform(gfx_t *dst, gfx_t* src, gfx_blend_t blend, gfx_clip_t* clip, float *matrix);
