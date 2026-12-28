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
#include <gfx.h>
#include <stdlib.h>
#include <dirent.h>
#include <ft2build.h>
#include <freetype/freetype.h>
#include <freetype/ftsnames.h>
#include <stdio.h>
#include "../mcrs.h"
#include "../disto.h"

#ifndef __USE_FREETYPE
# error Compiling freetype addon, but forgot to define __USE_FREETYPE
#endif


FT_Library library;
bool __freetype_initialized = false;

/* Directories of fonts, including their sub-directories.
 * The variable LGFX_FONTS gives another one, used first. */
static const char *fonts_dirs[] = {
#if defined __RESX_PROJ_DIR
    "../../src/desktop/resx/fonts",
#elif defined _WIN32
    "C:/Windows/Fonts",
#elif defined __APPLE__
    "/System/Library/Fonts",
    "/Library/Fonts",
#else
    "/usr/share/fonts",
#endif
    NULL,
};

void gfx_write_prepare_freetype(const gfx_font_t *font)
{
    FT_Set_Char_Size((FT_Face)font->face, 0, font->size * 64.0f /* 1/64th pts */, 96, 96);
}

int gfx_glyph_freetype(gfx_t *gfx, const FT_Face face, uint32_t unicode, uint32_t fg, uint32_t bg, int x, int y, const gfx_clip_t *clip)
{
    FT_GlyphSlot slot = face->glyph;
    FT_UInt glyph_index = FT_Get_Char_Index(face, unicode);
    if (FT_Load_Glyph(face, glyph_index, FT_LOAD_DEFAULT) != 0)
        return 0;
    if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0)
        return slot->advance.x >> 6;

    int minx = clip == NULL ? 0 : MAX(0, clip->left);
    int maxx = clip == NULL ? gfx->width : MIN(gfx->width, clip->right);
    int miny = clip == NULL ? 0 : MAX(0, clip->top);
    int maxy = clip == NULL ? gfx->height : MIN(gfx->height, clip->bottom);

    // Draw
    fg = fg & 0xffffff;
    for (unsigned i = 0; i < slot->bitmap.rows; ++i) {
        int py = y - slot->bitmap_top + (int)i;
        if (py < miny || py >= maxy)
            continue;
        uint32_t *row = (uint32_t *)&gfx->pixels[py * gfx->pitch];
        for (unsigned j = 0; j < slot->bitmap.width; ++j) {
            int px = x + slot->bitmap_left + (int)j;
            if (px < minx || px >= maxx)
                continue;
            int a = slot->bitmap.buffer[i * slot->bitmap.pitch + j];
            // a = MIN(a * 2, 0xff);
            if (a > 0)
                row[px] = gfx_upper_alpha_blend(row[px], fg | ((uint32_t)a << 24));
        }
    }

    return slot->advance.x >> 6;
}

int unichar(const char **txt);

int gfx_mesure_freetype(FT_Face face, const char *text, gfx_text_metrics_t *metrics)
{
    int width = 0, height = 0, yBearing = 0;

    FT_GlyphSlot slot = face->glyph;
    while (*text) {
        int unicode = unichar(&text);
        if (unicode < 0)
            return -1;
        FT_UInt glyph_index = FT_Get_Char_Index(face, unicode);
        if (FT_Load_Glyph(face, glyph_index, FT_LOAD_DEFAULT) != 0)
            continue;

        yBearing = MAX(yBearing, slot->metrics.horiBearingY);
        width += slot->advance.x;
        height = MAX(height, slot->metrics.vertAdvance);
    }

    metrics->width = width >> 6;
    metrics->baseline = yBearing >> 6;
    metrics->height = height >> 6;
    return 0;
}

static const char *style_name[] = {
    "Regular",
    "Italic",
    "Hairline",
    "Hairline Italic",
    "Thin",
    "Thin Italic",
    "Light",
    "Light Italic",
    "Medium",
    "Medium Italic",
    "Semibold",
    "Semibold Italic",
    "Bold",
    "Bold Italic",
    "Black",
    "Black Italic",
    "Heavy",
    "Heavy Italic",
    "Solid",
};

LIBAPI FT_Library gfx_ft_libary()
{
    if (!__freetype_initialized)
        __freetype_initialized = FT_Init_FreeType(&library) == 0;
    return library;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

/* List of the installed fonts, opening all the files takes time so we do it once */
struct font_file {
    char *path;
    int index;
    char *family;
    char *style;
    struct font_file *next;
};

static struct font_file *font_files = NULL;
static struct font_file **font_last = &font_files;

static void gfx_ft_add_file(const char *path)
{
    int i, count = 1;
    for (i = 0; i < count; ++i) {
        FT_Face face;
        if (FT_New_Face(library, path, i, &face) != 0)
            return;
        count = face->num_faces;
        struct font_file *file = calloc(1, sizeof(struct font_file));
        if (file != NULL && face->family_name != NULL) {
            file->path = strdup(path);
            file->index = i;
            file->family = strdup(face->family_name);
            file->style = strdup(face->style_name ? face->style_name : "Regular");
            *font_last = file;
            font_last = &file->next;
        } else
            free(file);
        FT_Done_Face(face);
    }
}

static bool gfx_ft_is_font(const char *name)
{
    static const char *exts[] = { ".ttf", ".otf", ".ttc", ".otc", ".pfb", NULL };
    size_t lg = strlen(name);
    for (int i = 0; exts[i] != NULL; ++i) {
        if (lg > 4 && stricmp(&name[lg - 4], exts[i]) == 0)
            return true;
    }
    return false;
}

static void gfx_ft_scan(const char *path, int depth)
{
    char buf[BUFSIZ];
    struct dirent *de;
    DIR *dir = opendir(path);
    if (dir == NULL)
        return;
    while ((de = readdir(dir)) != NULL) {
        if (de->d_name[0] == '.')
            continue;
        snprintf(buf, BUFSIZ, "%s/%s", path, de->d_name);
        if (gfx_ft_is_font(de->d_name))
            gfx_ft_add_file(buf);
        else if (depth > 0)
            gfx_ft_scan(buf, depth - 1);
    }
    closedir(dir);
}

static void gfx_ft_load_list()
{
    static bool loaded = false;
    if (loaded || gfx_ft_libary() == NULL)
        return;
    loaded = true;
    const char *path = getenv("LGFX_FONTS");
    if (path != NULL)
        gfx_ft_scan(path, 4);
    for (int i = 0; fonts_dirs[i] != NULL; ++i)
        gfx_ft_scan(fonts_dirs[i], 4);

    // Those installed by the user
#if defined __APPLE__ || defined __linux__
    char buf[BUFSIZ];
    const char *home = getenv("HOME");
    if (home != NULL) {
#  if defined __APPLE__
        snprintf(buf, BUFSIZ, "%s/Library/Fonts", home);
#  else
        snprintf(buf, BUFSIZ, "%s/.local/share/fonts", home);
#  endif
        gfx_ft_scan(buf, 4);
    }
#endif
}

/* Look for a font, returns the index of the face on the file `buf` or -1 */
LIBAPI int gfx_ft_search_font(const char *family, int style, char *buf, size_t len)
{
    if (style < 0 || style >= GFXFT_END)
        style = GFXFT_REGULAR;

    gfx_ft_load_list();
    for (struct font_file *file = font_files; file != NULL; file = file->next) {
        if (stricmp(file->family, family) == 0 && stricmp(file->style, style_name[style]) == 0) {
            snprintf(buf, len, "%s", file->path);
            return file->index;
        }
    }
    return -1;
}

gfx_font_t *gfx_load_freetype(const char *family, float size, int style)
{
    FT_Face face = NULL;
    char buf[BUFSIZ];

    // Without this font we look for another style, then for a common font
    static const char *others[] = { "Consolas", "Liberation Sans", "DejaVu Sans" };
    int num = gfx_ft_search_font(family, style, buf, BUFSIZ);
    if (num < 0)
        num = gfx_ft_search_font(family, GFXFT_REGULAR, buf, BUFSIZ);
    for (size_t i = 0; num < 0 && i < sizeof(others) / sizeof(*others); ++i)
        num = gfx_ft_search_font(others[i], GFXFT_REGULAR, buf, BUFSIZ);
    if (num < 0 || FT_New_Face(library, buf, num, &face) != 0)
        return NULL;

    gfx_font_t *font = calloc(1, sizeof(gfx_font_t));
    if (font == NULL || FT_Set_Char_Size(face, 0, size * 64, 96, 96) != 0) {
        free(font);
        FT_Done_Face(face);
        return NULL;
    }

    font->mode = GFX_FT_FREETYPE;
    font->size = size;
    font->style = style;
    font->family = strdup(face->family_name);
    font->stylename = strdup(face->style_name ? face->style_name : "Regular");
    font->face = (void *)face;
    return font;
}

void gfx_clear_freetype(gfx_font_t *font)
{
    FT_Done_Face((FT_Face)font->face);
    free(font->family);
    free(font->stylename);
    free(font);
}
