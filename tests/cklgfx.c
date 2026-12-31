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
#include <unistd.h>
#include <fcntl.h>
#include "gfx.h"
#include "keycodes.h"
#include "ck.h"

/* Test of the drawing functions, the images, the fonts and the events.
 * It uses the back-end `bmp`, so it doesn't need any display. */

LIBAPI int unichar(const char **txt);
LIBAPI int utf8char(int uni, char *buf);

#define PX(g,x,y)  ((g)->pixels4[(y) * (g)->pitch / 4 + (x)])
#define TMP "/tmp/cklgfx"

static gfx_t *surface(int width, int height, uint32_t color)
{
    gfx_t *gfx = gfx_create_surface(width, height);
    gfx_map(gfx);
    gfx_fill(gfx, color, GFX_NOBLEND, NULL);
    return gfx;
}

/* Number of pixels with this color */
static int count(gfx_t *gfx, uint32_t color)
{
    int n = 0;
    for (int i = 0; i < gfx->width * gfx->height; ++i)
        n += gfx->pixels4[i] == color;
    return n;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static void test_color()
{
    ck_eq(GFX_ARGB(1, 2, 3, 4), 0x01020304);
    ck_eq(GFX_ARGB(0, 1 | 2, 0, 0), 0x030000);
    ck_eq(GFX_RGB(0, 2, 3, 4), 0xff020304);

    // Transparent and opaque colors
    ck_eq(gfx_alpha_blend(0xff102030, 0x00ffffff), 0xff102030);
    ck_eq(gfx_alpha_blend(0xff102030, 0xff405060), 0xff405060);
    ck_eq(gfx_alpha_blend(0x00102030, 0x80405060), 0x80405060);
    ck_eq(gfx_upper_alpha_blend(0x00102030, 0x00ffffff), 0xff102030);
    ck_eq(gfx_upper_alpha_blend(0x00102030, 0xff405060), 0xff405060);
    // Half white over black
    ck_eq(gfx_upper_alpha_blend(0xff000000, 0x80ffffff), 0xff808080);
    ck_eq(gfx_alpha_blend(0xff000000, 0x80ffffff), 0xff808080);

    uint32_t prev = gfx_select_color(0x123456);
    ck_eq(prev, 0xff0000);
    ck_eq(gfx_selected_blend(0xaa, 0x123456), 0xaa);
    ck_eq(gfx_selected_blend(0xaa, 0xff0000), 0xff0000);
    ck_eq(gfx_select_color(prev), 0x123456);
}

static void test_fill()
{
    gfx_clip_t rc;
    gfx_t *gfx = surface(20, 10, 0x11);
    ck_eq(count(gfx, 0x11), 200);

    gfx_clip_set(&rc, 5, 2, 4, 3);
    gfx_fill(gfx, 0x22, GFX_NOBLEND, &rc);
    ck_eq(count(gfx, 0x22), 12);
    ck_eq(PX(gfx, 5, 2), 0x22);
    ck_eq(PX(gfx, 8, 4), 0x22);
    ck_eq(PX(gfx, 9, 4), 0x11);
    ck_eq(PX(gfx, 8, 5), 0x11);

    // Partially or completely outside
    gfx_clip_set(&rc, -5, -5, 7, 6);
    gfx_fill(gfx, 0x33, GFX_NOBLEND, &rc);
    ck_eq(count(gfx, 0x33), 2);
    gfx_clip_set(&rc, 18, 9, 100, 100);
    gfx_fill(gfx, 0x44, GFX_NOBLEND, &rc);
    ck_eq(count(gfx, 0x44), 2);
    gfx_clip_set(&rc, 20, 0, 5, 5);
    gfx_fill(gfx, 0x55, GFX_NOBLEND, &rc);
    gfx_clip_set(&rc, 5, 5, -2, 2);
    gfx_fill(gfx, 0x55, GFX_NOBLEND, &rc);
    ck_eq(count(gfx, 0x55), 0);

    // All the widths, as the copy is done by blocks
    for (int i = 1; i <= 20; ++i) {
        gfx_fill(gfx, 0, GFX_NOBLEND, NULL);
        gfx_clip_set(&rc, 0, 3, i, 1);
        gfx_fill(gfx, 0x66, GFX_NOBLEND, &rc);
        ck_eq(count(gfx, 0x66), i);
    }
    gfx_destroy(gfx);
}

static void test_blit()
{
    gfx_clip_t rc, src;
    gfx_t *dst = surface(16, 12, 0);
    gfx_t *img = surface(8, 6, 0);
    for (int i = 0; i < 48; ++i)
        img->pixels4[i] = 0xff000000 | (i + 1);

    gfx_blit(dst, img, GFX_NOBLEND, NULL, NULL);
    ck_eq(count(dst, 0), 16 * 12 - 48);
    ck_eq(PX(dst, 7, 5), 0xff000000 | 48);

    // At another position, limited by the size of the image
    gfx_fill(dst, 0, GFX_NOBLEND, NULL);
    gfx_clip_set(&rc, 4, 3, 100, 100);
    gfx_blit(dst, img, GFX_NOBLEND, &rc, NULL);
    ck_eq(count(dst, 0), 16 * 12 - 48);
    ck_eq(PX(dst, 4, 3), 0xff000001);
    ck_eq(PX(dst, 11, 8), 0xff000000 | 48);

    // Outside of the destination
    gfx_fill(dst, 0, GFX_NOBLEND, NULL);
    gfx_clip_set(&rc, -3, -2, 8, 6);
    gfx_blit(dst, img, GFX_ALPHA_BLEND, &rc, NULL);
    ck_eq(count(dst, 0), 16 * 12 - 5 * 4);
    ck_eq(PX(dst, 0, 0), 0xff000000 | (2 * 8 + 3 + 1));
    gfx_fill(dst, 0, GFX_NOBLEND, NULL);
    gfx_clip_set(&rc, 14, 11, 8, 6);
    gfx_blit(dst, img, GFX_UPPER_BLEND, &rc, NULL);
    ck_eq(count(dst, 0), 16 * 12 - 2);
    ck_eq(PX(dst, 15, 11), 0xff000002);

    // Only a part of the source
    gfx_fill(dst, 0, GFX_NOBLEND, NULL);
    gfx_clip_set(&rc, 1, 1, 8, 6);
    gfx_clip_set(&src, 2, 3, 4, 2);
    gfx_blit(dst, img, GFX_NOBLEND, &rc, &src);
    ck_eq(count(dst, 0), 16 * 12 - 8);
    ck_eq(PX(dst, 1, 1), 0xff000000 | (3 * 8 + 2 + 1));
    ck_eq(PX(dst, 4, 2), 0xff000000 | (4 * 8 + 5 + 1));

    gfx_destroy(img);
    gfx_destroy(dst);
}

static void test_scale()
{
    gfx_clip_t rc, src;
    gfx_t *dst = surface(16, 12, 0);
    gfx_t *img = surface(2, 2, 0);
    PX(img, 0, 0) = 0xff0000ff;
    PX(img, 1, 0) = 0xff00ff00;
    PX(img, 0, 1) = 0xffff0000;
    PX(img, 1, 1) = 0x80ffffff;

    gfx_clip_set(&rc, 4, 2, 8, 8);
    gfx_blit_scale(dst, img, GFX_NOBLEND, &rc, NULL);
    ck_eq(count(dst, 0), 16 * 12 - 64);
    ck_eq(PX(dst, 4, 2), 0xff0000ff);
    ck_eq(PX(dst, 11, 2), 0xff00ff00);
    ck_eq(PX(dst, 4, 9), 0xffff0000);
    ck_eq(PX(dst, 11, 9), 0x80ffffff);

    // Each quarter goes outside
    gfx_fill(dst, 0, GFX_NOBLEND, NULL);
    gfx_clip_set(&rc, -4, -4, 24, 20);
    gfx_blit_scale(dst, img, GFX_NOBLEND, &rc, NULL);
    ck_eq(PX(dst, 0, 0), 0xff0000ff);
    ck_eq(PX(dst, 15, 11), 0x80ffffff);
    ck_eq(count(dst, 0), 0);

    // Only a pixel of the source
    gfx_clip_set(&src, 1, 0, 1, 1);
    gfx_blit_scale(dst, img, GFX_NOBLEND, NULL, &src);
    ck_eq(count(dst, 0xff00ff00), 16 * 12);
    gfx_destroy(img);

    // Reduce a uniform image, with every kind of ratio
    for (int i = 1; i < 40; ++i) {
        img = surface(i, 41 - i, 0xff336699);
        gfx_fill(dst, 0, GFX_NOBLEND, NULL);
        gfx_blit_scale(dst, img, GFX_NOBLEND, NULL, NULL);
        ck_eq(count(dst, 0xff336699), 16 * 12);
        gfx_destroy(img);
    }
    gfx_destroy(dst);
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static void test_utf8()
{
    static const struct {
        int uni;
        const char *txt;
    } tab[] = {
        { 'a', "a" }, { 0x7f, "\x7f" }, { 0x80, "\xc2\x80" }, { 0xe9, "\xc3\xa9" }, { 0x7ff, "\xdf\xbf" },
        { 0x800, "\xe0\xa0\x80" }, { 0x20ac, "\xe2\x82\xac" }, { 0xffff, "\xef\xbf\xbf" },
        { 0x10000, "\xf0\x90\x80\x80" }, { 0x1f600, "\xf0\x9f\x98\x80" },
    };
    char buf[8];
    for (size_t i = 0; i < sizeof(tab) / sizeof(*tab); ++i) {
        const char *ptr = tab[i].txt;
        ck_eq(utf8char(tab[i].uni, buf), strlen(tab[i].txt));
        ck_ok(strcmp(buf, tab[i].txt) == 0);
        ck_eq(unichar(&ptr), tab[i].uni);
        ck_eq(*ptr, 0);
    }
    ck_eq(utf8char(-1, buf), -1);

    // Truncated text: don't read after the end
    char *txt = strdup("\xe2\x82");
    const char *ptr = txt;
    ck_eq(unichar(&ptr), 0xfffd);
    ck_eq(ptr - txt, 2);
    free(txt);
}

static void test_font()
{
    static const float sizes[] = { 1, 8, 9, 10, 13, 15, 72 };
    gfx_text_metrics_t m, one;
    gfx_clip_t rc;
    for (size_t i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i) {
        gfx_font_t *font = gfx_font(NULL, sizes[i], 0);
        ck_ok(font != NULL);
        ck_eq(gfx_measure_text(font, "W", &one), 0);
        ck_eq(gfx_measure_text(font, "Hello", &m), 0);
        ck_ok(one.width > 0 && one.height > 0 && one.baseline > 0);
        ck_eq(m.width, one.width * 5);
        ck_eq(gfx_measure_text(font, "", &m), 0);
        ck_eq(m.width, 0);

        gfx_t *gfx = surface(60, 40, 0);
        ck_eq(gfx_glyph(gfx, font, 'W', 1, 2, 10, 20, NULL), one.width);
        ck_eq(count(gfx, 1) + count(gfx, 2), one.width * one.height);
        ck_ok(count(gfx, 1) > 5);

        // Characters unknown by this font
        gfx_glyph(gfx, font, 0, 1, 2, 10, 20, NULL);
        gfx_glyph(gfx, font, 0x1f600, 1, 2, 10, 20, NULL);

        // The visible part must be the same when it's cut
        gfx_t *full = surface(60, 40, 0);
        gfx_glyph(full, font, 'W', 1, 2, 20, 20, NULL);
        gfx_fill(gfx, 0, GFX_NOBLEND, NULL);
        gfx_clip_set(&rc, 22, 14, 3, 4);
        gfx_glyph(gfx, font, 'W', 1, 2, 20, 20, &rc);
        ck_eq(count(gfx, 0), 60 * 40 - 12);
        for (int y = 14; y < 18; ++y)
            for (int x = 22; x < 25; ++x)
                ck_eq(PX(gfx, x, y), PX(full, x, y));
        gfx_destroy(full);

        // gfx_write() keeps the background
        gfx_fill(gfx, 7, GFX_NOBLEND, NULL);
        gfx_write(gfx, font, "W", 1, 10, 20, NULL);
        ck_ok(count(gfx, 1) > 5);
        ck_eq(count(gfx, 1) + count(gfx, 7), 60 * 40);

        // On the borders
        gfx_write(gfx, font, "Hello world", 1, -4, 3, NULL);
        gfx_write(gfx, font, "Hello world", 1, 40, 43, NULL);
        gfx_write(gfx, font, "Hello", 1, 500, 500, NULL);
        gfx_write(gfx, font, "Hello", 1, -500, -500, NULL);
        gfx_destroy(gfx);
        gfx_clear_font(font);
    }

    // An unknown family gives another font, never NULL
    gfx_font_t *font = gfx_font("No such font", 12, GFXFT_BOLD);
    ck_ok(font != NULL);
    if (font != NULL) {
        gfx_t *gfx = surface(60, 40, 0);
        ck_eq(gfx_measure_text(font, "Hello", &m), 0);
        ck_ok(m.width > 0 && m.height > 0);
        gfx_write(gfx, font, "Hello", 0xffffff, 40, 30, NULL);
        gfx_write(gfx, font, "Hello", 0xffffff, -9, 45, NULL);
        ck_ok(count(gfx, 0) < 60 * 40);
        gfx_destroy(gfx);
        gfx_clear_font(font);
    }
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static void put_file(const char *path, const void *buf, size_t lg)
{
    FILE *fp = fopen(path, "wb");
    fwrite(buf, 1, lg, fp);
    fclose(fp);
}

static void test_bmp()
{
    // Each width uses another alignment
    for (int w = 1; w <= 5; ++w) {
        gfx_t *gfx = surface(w, 3, 0);
        for (int i = 0; i < w * 3; ++i)
            gfx->pixels4[i] = GFX_RGB(0, i * 10, 255 - i, i);
        ck_eq(gfx_save_image(gfx, TMP ".bmp"), 0);
        gfx_t *img = gfx_load_image(TMP ".bmp");
        ck_ok(img != NULL);
        if (img != NULL) {
            ck_eq(img->width, w);
            ck_eq(img->height, 3);
            ck_ok(memcmp(img->pixels, gfx->pixels, w * 3 * 4) == 0);
            gfx_destroy(img);
        }
        // A truncated image
        ck_eq(truncate(TMP ".bmp", 54 + 5), 0);
        ck_ok(gfx_load_image(TMP ".bmp") == NULL);
        gfx_destroy(gfx);
    }

    // 8 bits with a palette of two colors, the first row is the bottom
    uint8_t pal[] = {
        'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 62, 0, 0, 0,
        40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 8, 0, 0, 0, 0, 0, 8, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0,
        0x10, 0x20, 0x30, 0, 0x40, 0x50, 0x60, 0,
        0, 1, 0, 0, 1, 1, 0, 0,
    };
    put_file(TMP ".bmp", pal, sizeof(pal));
    gfx_t *img = gfx_load_image(TMP ".bmp");
    ck_ok(img != NULL);
    if (img != NULL) {
        ck_eq(PX(img, 0, 1), 0xff302010);
        ck_eq(PX(img, 1, 1), 0xff605040);
        ck_eq(PX(img, 0, 0), 0xff605040);
        gfx_destroy(img);
    }

    // Wrong sizes
    memset(&pal[18], 0xff, 4);
    put_file(TMP ".bmp", pal, sizeof(pal));
    ck_ok(gfx_load_image(TMP ".bmp") == NULL);
    unlink(TMP ".bmp");
}

static void test_tga()
{
    uint8_t head[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 2, 0, 24, 0 };
    uint8_t raw[] = { 1, 2, 3, 1, 2, 3, 1, 2, 3, 4, 5, 6, 7, 8, 9, 4, 5, 6 };
    // Repeat 3 pixels, then 3 others
    uint8_t rle[] = { 0x82, 1, 2, 3, 0x02, 4, 5, 6, 7, 8, 9, 4, 5, 6 };
    uint8_t gray[] = { 0x81, 7, 0x03, 1, 2, 3, 4 };
    uint8_t buf[64];

    for (int i = 0; i < 2; ++i) {
        head[2] = i == 0 ? 2 : 10;
        memcpy(buf, head, 18);
        memcpy(&buf[18], i == 0 ? raw : rle, i == 0 ? sizeof(raw) : sizeof(rle));
        put_file(TMP ".tga", buf, 18 + (i == 0 ? sizeof(raw) : sizeof(rle)));
        gfx_t *img = gfx_load_image(TMP ".tga");
        ck_ok(img != NULL);
        if (img == NULL)
            continue;
        ck_eq(PX(img, 0, 1), 0xff030201);
        ck_eq(PX(img, 2, 1), 0xff030201);
        ck_eq(PX(img, 0, 0), 0xff060504);
        ck_eq(PX(img, 1, 0), 0xff090807);
        gfx_destroy(img);
    }

    head[2] = 11;
    head[16] = 8;
    memcpy(buf, head, 18);
    memcpy(&buf[18], gray, sizeof(gray));
    put_file(TMP ".tga", buf, 18 + sizeof(gray));
    gfx_t *img = gfx_load_image(TMP ".tga");
    ck_ok(img != NULL);
    if (img != NULL) {
        ck_eq(PX(img, 1, 1), 0xff070707);
        ck_eq(PX(img, 2, 1), 0xff010101);
        ck_eq(PX(img, 2, 0), 0xff040404);
        gfx_destroy(img);
    }
    unlink(TMP ".tga");
}

static void test_images()
{
    ck_ok(gfx_load_image("/no/such/file.bmp") == NULL);
    put_file(TMP, "?", 1);
    ck_ok(gfx_load_image(TMP) == NULL); // Without extension
    unlink(TMP);
    put_file(TMP ".png", "not a png but long enough", 25);
    ck_ok(gfx_load_image(TMP ".png") == NULL);

#if defined __USE_PNG
    // 2x1, RGB without transparency
    static const uint8_t png[] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00, 0x00, 0x7b, 0x40, 0xe8,
        0xdd, 0x00, 0x00, 0x00, 0x0f, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x10, 0x50, 0x30, 0x70,
        0x08, 0x48, 0x00, 0x00, 0x03, 0x87, 0x01, 0x51, 0x30, 0x79, 0x74, 0xe6, 0x00, 0x00, 0x00, 0x00,
        0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
    put_file(TMP ".png", png, sizeof(png));
    gfx_t *img = gfx_load_image(TMP ".png");
    ck_ok(img != NULL);
    if (img != NULL) {
        ck_eq(img->width, 2);
        ck_eq(img->height, 1);
        ck_eq(PX(img, 0, 0), 0xff102030);
        ck_eq(PX(img, 1, 0), 0xff405060);
        gfx_destroy(img);
    }
    put_file(TMP ".png", png, 50); // Truncated
    ck_ok(gfx_load_image(TMP ".png") == NULL);
#endif
    unlink(TMP ".png");
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static void test_events()
{
    gfx_msg_t msg;
    gfx_t *win = gfx_create_window(100, 50);
    ck_ok(win != NULL);

    // The messages must be read in the same order, more than once around the queue
    for (int k = 0; k < 5; ++k) {
        for (int i = 0; i < 10; ++i)
            ck_eq(gfx_push(win, GFX_EV_KEYPRESS, 'a' + i, 0), 0);
        for (int i = 0; i < 10; ++i) {
            ck_eq(gfx_poll(&msg), 0);
            ck_eq(msg.message, GFX_EV_KEYPRESS);
            ck_eq(msg.param1, 'a' + i);
            ck_ok(msg.gfx == win);
        }
    }

    // When it's full
    int n = 0;
    while (n < 1000 && gfx_push(NULL, GFX_EV_TIMER, n, 0) == 0)
        ++n;
    ck_ok(n >= 16 && n < 1000);
    for (int i = 0; i < n; ++i) {
        ck_eq(gfx_poll(&msg), 0);
        ck_eq(msg.param1, i);
        gfx_handle(&msg); // This one has no window
    }

    msg.gfx = NULL;
    msg.message = GFX_EV_MOUSEMOVE;
    gfx_handle(&msg);
    msg.message = GFX_EV_KEYDOWN;
    gfx_handle(&msg);

    msg.gfx = win;
    msg.message = GFX_EV_MOUSEMOVE;
    msg.param1 = GFX_POINT(30, 20);
    gfx_handle(&msg);
    msg.param1 = GFX_POINT(25, 27);
    gfx_handle(&msg);
    ck_eq(win->seat->mouse_x, 25);
    ck_eq(win->seat->mouse_y, 27);
    ck_eq(win->seat->rel_x, -5);
    ck_eq(win->seat->rel_y, 7);

    msg.message = GFX_EV_RESIZE;
    msg.param1 = GFX_POINT(200, 80);
    gfx_handle(&msg);
    ck_eq(gfx_width(win), 200);
    ck_eq(gfx_height(win), 80);
    ck_ok(gfx_map(win) != NULL);
    gfx_fill(win, 0, GFX_NOBLEND, NULL);
    gfx_destroy(win);
}

/* Press the keys, or release those with a negative code. Returns the characters */
static const char *type(gfx_t *win, const int *codes)
{
    static char buf[64];
    gfx_msg_t msg;
    int lg = 0;
    for (; *codes; ++codes) {
        msg.gfx = win;
        msg.message = *codes < 0 ? GFX_EV_KEYUP : GFX_EV_KEYDOWN;
        msg.param1 = abs(*codes);
        gfx_handle(&msg);
    }
    gfx_push(win, GFX_EV_TIMER, 0, 0);
    while (gfx_poll(&msg) == 0 && msg.message == GFX_EV_KEYPRESS)
        lg += utf8char(msg.param1, &buf[lg]);
    buf[lg] = '\0';
    return buf;
}

static void test_keyboard()
{
    enum { SHIFT = 0x2a, CTRL = 0x1d, CAPS = 0x3a, A = 0x1e, E = 0x12, T = 0x14, QUOTE = 0x28, SPACE = 0x39, ONE = 2 };
    gfx_t *win = gfx_create_window(10, 10);
#define TYPE(...)  type(win, (int[]) { __VA_ARGS__, 0 })
    ck_ok(strcmp(TYPE(A, -A, E, -E, ONE, -ONE), "ae1") == 0);
    ck_ok(strcmp(TYPE(SHIFT, A, -A, ONE, -ONE, -SHIFT, A, -A), "A!a") == 0);
    ck_ok(strcmp(TYPE(CAPS, -CAPS, A, -A, SHIFT, A, -A, -SHIFT), "Aa") == 0);
    ck_ok(strcmp(TYPE(CAPS, -CAPS, A, -A), "a") == 0);
    // Alternative keys
    win->seat->kdb_status = 0;
    ck_ok(strcmp(TYPE(QUOTE, -QUOTE, E, -E), "\xc3\xa9") == 0);
    ck_ok(strcmp(TYPE(QUOTE, -QUOTE, SPACE, -SPACE), "'") == 0);
    ck_ok(strcmp(TYPE(QUOTE, -QUOTE, T, -T), "'t") == 0);
    ck_ok(strcmp(TYPE(QUOTE, -QUOTE, SHIFT, E, -E, -SHIFT), "\xc3\x89") == 0);
    ck_eq(win->seat->kdb_status, 0);

    gfx_msg_t msg = { GFX_EV_KEYDOWN, 0, CTRL, 0, win };
    gfx_handle(&msg);
    msg.param1 = A;
    gfx_handle(&msg);
    ck_eq(gfx_poll(&msg), 0);
    ck_eq(msg.message, GFX_EV_KEYPRESS);
    ck_eq(msg.param1, 'a');
    ck_eq(msg.param2, 1);
    gfx_destroy(win);
}

/* Read the events as a program does, `bmp` takes those on the standard input */
static void test_script()
{
    static const char script[] = "MOUSE 12 34\nBTNDOWN 1\nBTNUP 1\nKEY S+a\nRESIZE 40 30\nTIMER\n";
    static const int expect[] = {
        GFX_EV_MOUSEMOVE, GFX_EV_BTNDOWN, GFX_EV_BTNUP, GFX_EV_KEYDOWN, GFX_EV_KEYDOWN, GFX_EV_KEYUP, GFX_EV_KEYUP,
        GFX_EV_KEYPRESS, GFX_EV_RESIZE, GFX_EV_TIMER, GFX_EV_QUIT,
    };
    put_file(TMP ".in", script, strlen(script));
    ck_ok(freopen(TMP ".in", "r", stdin) != NULL);
    gfx_t *win = gfx_create_window(20, 20);
    gfx_msg_t msg;
    for (size_t i = 0; i < sizeof(expect) / sizeof(*expect); ++i) {
        ck_eq(gfx_poll(&msg), 0);
        ck_eq(msg.message, expect[i]);
        if (msg.message == GFX_EV_KEYPRESS)
            ck_eq(msg.param1, 'A');
        gfx_handle(&msg);
    }
    ck_eq(win->seat->mouse_x, 12);
    ck_eq(win->seat->mouse_y, 34);
    ck_eq(win->width, 40);
    ck_eq(gfx_set_caption(win, "Test", 0), -1); // This back-end has no title
    ck_eq(gfx_set_caption(NULL, "Test", 0), -1);
    gfx_destroy(win);
    unlink(TMP ".in");
}

int main()
{
    test_color();
    test_fill();
    test_blit();
    test_scale();
    test_utf8();
    test_font();
    test_bmp();
    test_tga();
    test_images();
    test_events();
    test_keyboard();
    test_script();
    return ck_result("cklgfx");
}
