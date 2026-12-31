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
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
// Those names are also used on <keycodes.h>
#define KMOD_NONE SDLMOD_NONE
#define KMOD_LSHIFT SDLMOD_LSHIFT
#define KMOD_RSHIFT SDLMOD_RSHIFT
#define KMOD_LCTRL SDLMOD_LCTRL
#define KMOD_RCTRL SDLMOD_RCTRL
#define KMOD_LALT SDLMOD_LALT
#define KMOD_RALT SDLMOD_RALT
#define KMOD_LGUI SDLMOD_LGUI
#define KMOD_RGUI SDLMOD_RGUI
#define KMOD_NUM SDLMOD_NUM
#define KMOD_CAPS SDLMOD_CAPS
#define KMOD_SCROLL SDLMOD_SCROLL
#define KMOD_CTRL SDLMOD_CTRL
#define KMOD_SHIFT SDLMOD_SHIFT
#define KMOD_ALT SDLMOD_ALT
#define KMOD_GUI SDLMOD_GUI
#include <SDL.h>
#undef KMOD_NONE
#undef KMOD_LSHIFT
#undef KMOD_RSHIFT
#undef KMOD_LCTRL
#undef KMOD_RCTRL
#undef KMOD_LALT
#undef KMOD_RALT
#undef KMOD_LGUI
#undef KMOD_RGUI
#undef KMOD_NUM
#undef KMOD_CAPS
#undef KMOD_SCROLL
#undef KMOD_CTRL
#undef KMOD_SHIFT
#undef KMOD_ALT
#undef KMOD_GUI
#include "gfx.h"
#include "keycodes.h"
#include "../mcrs.h"
#include "../disto.h"

/* Back-end using SDL2: made for macOS, it also works on Linux (X11 or Wayland).
 * SDL must be used from the main thread, that's mandatory on macOS. */

struct sdlwin {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int tex_width, tex_height;
    Uint32 id;
    gfx_t *gfx;
    struct sdlwin *next;
};

static struct sdlwin *sdl_windows = NULL;

/* Only one tick is queued at a time, so a slow program isn't flooded */
static SDL_TimerID sdl_timer = 0;
static SDL_atomic_t sdl_tick;
static int sdl_interval = 0;

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

LIBAPI int gfx_clipboard_copy(const char *buf, int len)
{
    if (buf == NULL || len < 0)
        return -1;
    char *text = malloc(len + 1);
    if (text == NULL)
        return -1;
    memcpy(text, buf, len);
    text[len] = '\0';
    int ret = SDL_SetClipboardText(text);
    free(text);
    return ret == 0 ? len : -1;
}

LIBAPI int gfx_clipboard_paste(char *buf, int len)
{
    if (buf == NULL)
        return -1;
    char *text = SDL_GetClipboardText();
    if (text == NULL)
        return -1;
    int size = strlen(text);
    if (size < len)
        memcpy(buf, text, size + 1);
    else
        size = 0;
    SDL_free(text);
    return size;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

/* The library uses the scan-codes of the PC keyboards, the same as Linux */
static int sdl_scancode(SDL_Scancode code)
{
    static const uint8_t letters[] = {
        0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, // A-M
        0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c, // N-Z
    };
    static const uint8_t keypad[] = {
        0x4f, 0x50, 0x51, 0x4b, 0x4c, 0x4d, 0x47, 0x48, 0x49, 0x52, 0x53, // 1-9, 0 and dot
    };

    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
        return letters[code - SDL_SCANCODE_A];
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_0)
        return 0x02 + code - SDL_SCANCODE_1;
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F10)
        return 0x3b + code - SDL_SCANCODE_F1;
    if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_PERIOD)
        return keypad[code - SDL_SCANCODE_KP_1];

    switch (code) {
    case SDL_SCANCODE_ESCAPE: return 0x01;
    case SDL_SCANCODE_MINUS: return 0x0c;
    case SDL_SCANCODE_EQUALS: return 0x0d;
    case SDL_SCANCODE_BACKSPACE: return 0x0e;
    case SDL_SCANCODE_TAB: return 0x0f;
    case SDL_SCANCODE_LEFTBRACKET: return 0x1a;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1b;
    case SDL_SCANCODE_RETURN: return 0x1c;
    case SDL_SCANCODE_LCTRL: return 0x1d;
    case SDL_SCANCODE_SEMICOLON: return 0x27;
    case SDL_SCANCODE_APOSTROPHE: return 0x28;
    case SDL_SCANCODE_GRAVE: return 0x29;
    case SDL_SCANCODE_LSHIFT: return 0x2a;
    case SDL_SCANCODE_BACKSLASH: return 0x2b;
    case SDL_SCANCODE_COMMA: return 0x33;
    case SDL_SCANCODE_PERIOD: return 0x34;
    case SDL_SCANCODE_SLASH: return 0x35;
    case SDL_SCANCODE_RSHIFT: return 0x36;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x37;
    case SDL_SCANCODE_LALT: return 0x38;
    case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_CAPSLOCK: return 0x3a;
    case SDL_SCANCODE_NUMLOCKCLEAR: return 0x45;
    case SDL_SCANCODE_KP_MINUS: return 0x4a;
    case SDL_SCANCODE_KP_PLUS: return 0x4e;
    case SDL_SCANCODE_NONUSBACKSLASH: return 0x56;
    case SDL_SCANCODE_F11: return 0x57;
    case SDL_SCANCODE_F12: return 0x58;
    case SDL_SCANCODE_KP_ENTER: return 0x60;
    case SDL_SCANCODE_RCTRL: return 0x61;
    case SDL_SCANCODE_KP_DIVIDE: return 0x62;
    case SDL_SCANCODE_RALT: return 0x64;
    case SDL_SCANCODE_HOME: return 0x66;
    case SDL_SCANCODE_UP: return 0x67;
    case SDL_SCANCODE_PAGEUP: return 0x68;
    case SDL_SCANCODE_LEFT: return 0x69;
    case SDL_SCANCODE_RIGHT: return 0x6a;
    case SDL_SCANCODE_END: return 0x6b;
    case SDL_SCANCODE_DOWN: return 0x6c;
    case SDL_SCANCODE_PAGEDOWN: return 0x6d;
    case SDL_SCANCODE_INSERT: return 0x6e;
    case SDL_SCANCODE_DELETE: return 0x6f;
    case SDL_SCANCODE_PAUSE: return 0x77;
    case SDL_SCANCODE_LGUI: return 0x7d;
    case SDL_SCANCODE_RGUI: return 0x7e;
    default: return 0;
    }
}

/* The characters are given by the system (SDL_TEXTINPUT), so we respect the
 * layout of the user. gfx_handle() only has to handle the keys without any. */
static int sdl_layout[128][4];

static void sdl_layout_set(int code, int key)
{
    for (int i = 0; i < 4; ++i)
        sdl_layout[code][i] = key;
}

static void sdl_layout_init(void)
{
    static const int keys[][2] = {
        { 0x01, KEY_ESCAPE }, { 0x0e, KEY_BACKSPACE }, { 0x0f, KEY_TAB }, { 0x1c, '\n' }, { 0x60, '\n' },
        { 0x57, KEY_F11 }, { 0x58, KEY_F12 }, { 0x66, KEY_HOME }, { 0x67, KEY_UP }, { 0x68, KEY_PAGEUP },
        { 0x69, KEY_LEFT }, { 0x6a, KEY_RIGHT }, { 0x6b, KEY_END }, { 0x6c, KEY_DOWN }, { 0x6d, KEY_PAGEDOWN },
        { 0x6e, KEY_INSERT }, { 0x6f, KEY_DELETE }, { 0x77, KEY_BREAK }, { 0x45, KEY_NUM },
        { 0x1d, KEY_LCTRL }, { 0x61, KEY_RCTRL }, { 0x2a, KEY_LSHIFT }, { 0x36, KEY_RSHIFT }, { 0x38, KEY_LALT },
        { 0x64, KEY_RALT }, { 0x7d, KEY_LGUI }, { 0x7e, KEY_RGUI }, { 0x3a, KEY_CAPS },
        { 0, 0 },
    };
    for (int i = 0; keys[i][0]; ++i)
        sdl_layout_set(keys[i][0], keys[i][1]);
    for (int i = 0; i < 10; ++i)
        sdl_layout_set(0x3b + i, KEY_F1 + i);
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static struct sdlwin *sdl_find(Uint32 id)
{
    struct sdlwin *win = sdl_windows;
    while (win != NULL && win->id != id)
        win = win->next;
    return win;
}

static int gfx_present_sdl(struct sdlwin *win)
{
    if (win->texture == NULL)
        return -1;
    SDL_RenderClear(win->renderer);
    SDL_RenderCopy(win->renderer, win->texture, NULL, NULL);
    SDL_RenderPresent(win->renderer);
    return 0;
}

static int gfx_map_sdl(gfx_t *gfx)
{
    gfx->pitch = gfx->width * 4;
    gfx->pixels = calloc(gfx->pitch, gfx->height);
    return gfx->pixels == NULL ? -1 : 0;
}

static int gfx_unmap_sdl(gfx_t *gfx)
{
    free(gfx->pixels);
    gfx->pixels = NULL;
    return 0;
}

static int gfx_flip_sdl(gfx_t *gfx, gfx_clip_t *clip)
{
    struct sdlwin *win = (struct sdlwin *)gfx->fd;
    if (gfx->pixels == NULL)
        return -1;

    if (win->texture == NULL || win->tex_width != gfx->width || win->tex_height != gfx->height) {
        if (win->texture != NULL)
            SDL_DestroyTexture(win->texture);
        win->texture = SDL_CreateTexture(win->renderer, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, gfx->width, gfx->height);
        if (win->texture == NULL) {
            fprintf(stderr, "Unable to create a texture: %s\n", SDL_GetError());
            return -1;
        }
        SDL_SetTextureBlendMode(win->texture, SDL_BLENDMODE_NONE);
        win->tex_width = gfx->width;
        win->tex_height = gfx->height;
        clip = NULL; // The texture is empty
    }

    SDL_Rect rect = { 0, 0, gfx->width, gfx->height };
    if (clip != NULL) {
        rect.x = MAX(0, clip->left);
        rect.y = MAX(0, clip->top);
        rect.w = MIN(gfx->width, clip->right) - rect.x;
        rect.h = MIN(gfx->height, clip->bottom) - rect.y;
        if (rect.w <= 0 || rect.h <= 0)
            return 0;
    }
    if (SDL_UpdateTexture(win->texture, &rect, &gfx->pixels[rect.y * gfx->pitch + rect.x * 4], gfx->pitch) != 0)
        return -1;
    return gfx_present_sdl(win);
}

static void sdl_free(struct sdlwin *win)
{
    if (win->texture != NULL)
        SDL_DestroyTexture(win->texture);
    if (win->renderer != NULL)
        SDL_DestroyRenderer(win->renderer);
    if (win->window != NULL)
        SDL_DestroyWindow(win->window);
    free(win);
    if (sdl_windows != NULL)
        return;
    // That was the last window
    if (sdl_timer != 0)
        SDL_RemoveTimer(sdl_timer);
    sdl_timer = 0;
    SDL_AtomicSet(&sdl_tick, 0);
    SDL_Quit();
}

static int gfx_close_sdl(gfx_t *gfx)
{
    struct sdlwin *win = (struct sdlwin *)gfx->fd;
    struct sdlwin **ptr = &sdl_windows;
    while (*ptr != win)
        ptr = &(*ptr)->next;
    *ptr = win->next;
    sdl_free(win);
    return 0;
}

static int sdl_init(void)
{
    if (SDL_WasInit(SDL_INIT_VIDEO | SDL_INIT_TIMER) == (SDL_INIT_VIDEO | SDL_INIT_TIMER))
        return 0;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "Unable to start SDL: %s\n", SDL_GetError());
        return -1;
    }
    sdl_layout_init();
    return 0;
}

static int gfx_open_sdl(gfx_t *gfx)
{
    if (sdl_init() != 0)
        return -1;
    struct sdlwin *win = calloc(1, sizeof(struct sdlwin));
    if (win == NULL)
        return -1;

    win->window = SDL_CreateWindow("Kora", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   gfx->width, gfx->height, SDL_WINDOW_RESIZABLE);
    if (win->window != NULL)
        win->renderer = SDL_CreateRenderer(win->window, -1, 0);
    if (win->renderer == NULL) {
        fprintf(stderr, "Unable to create a window: %s\n", SDL_GetError());
        sdl_free(win);
        return -1;
    }

    win->id = SDL_GetWindowID(win->window);
    win->gfx = gfx;
    win->next = sdl_windows;
    sdl_windows = win;

    gfx->fd = (long)win;
    gfx->uid = win->id;
    gfx->seat->kdb_layout = (int *)sdl_layout;
    gfx->map = gfx_map_sdl;
    gfx->unmap = gfx_unmap_sdl;
    gfx->flip = gfx_flip_sdl;
    gfx->close = gfx_close_sdl;
    SDL_StartTextInput();
    return 0;
}

int gfx_open_device(gfx_t *gfx, const char *path)
{
    return -1;
}

LIBAPI int gfx_open_input(const char *path, int uid)
{
    return -1;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static int sdl_button(int button)
{
    switch (button) {
    case SDL_BUTTON_LEFT: return 1;
    case SDL_BUTTON_RIGHT: return 2;
    case SDL_BUTTON_MIDDLE: return 4;
    default: return 0;
    }
}

LIBAPI int unichar(const char **txt);

/* Read a key, returns 0 if the message is ready */
static int sdl_key(const SDL_KeyboardEvent *ev, gfx_t *gfx, gfx_msg_t *msg)
{
    msg->message = ev->type == SDL_KEYDOWN ? GFX_EV_KEYDOWN : GFX_EV_KEYUP;
    msg->param1 = sdl_scancode(ev->keysym.scancode);
    if (msg->param1 == 0)
        return -1;
    if (ev->type == SDL_KEYUP)
        return 0;

    // The system gives no text for the shortcuts, use the letter of the key
    int key = ev->keysym.sym;
    if (key < ' ' || key >= KEY_UNICODE_SPECIAL || key == SDLK_DELETE)
        return 0;
    if (ev->keysym.mod & (SDLMOD_LCTRL | SDLMOD_RCTRL))
        gfx_push(gfx, GFX_EV_KEYPRESS, key, 1);
    else if (ev->keysym.mod & (SDLMOD_LGUI | SDLMOD_RGUI))
        gfx_push(gfx, GFX_EV_KEYPRESS, key, 4);
    return 0;
}

static int gfx_poll_sdl(gfx_msg_t *msg)
{
    SDL_Event ev;
    struct sdlwin *win;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) { // Nothing can come without any window
        memset(msg, 0, sizeof(*msg));
        msg->message = GFX_EV_QUIT;
        return 0;
    }

    while (SDL_WaitEvent(&ev)) {
        memset(msg, 0, sizeof(*msg));
        switch (ev.type) {
        case SDL_QUIT:
            msg->message = GFX_EV_QUIT;
            return 0;

        case SDL_USEREVENT:
            SDL_AtomicSet(&sdl_tick, 0);
            msg->message = GFX_EV_TIMER;
            return 0;

        case SDL_WINDOWEVENT:
            win = sdl_find(ev.window.windowID);
            if (win == NULL)
                break;
            msg->gfx = win->gfx;
            if (ev.window.event == SDL_WINDOWEVENT_EXPOSED)
                gfx_present_sdl(win);
            else if (ev.window.event == SDL_WINDOWEVENT_CLOSE) {
                msg->message = GFX_EV_QUIT;
                return 0;
            } else if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                if (ev.window.data1 == win->gfx->width && ev.window.data2 == win->gfx->height)
                    break;
                msg->message = GFX_EV_RESIZE;
                msg->param1 = GFX_POINT(ev.window.data1, ev.window.data2);
                return 0;
            }
            break;

        case SDL_MOUSEMOTION:
            win = sdl_find(ev.motion.windowID);
            if (win == NULL)
                break;
            // The position can be out of the window while a button is hold
            msg->gfx = win->gfx;
            msg->message = GFX_EV_MOUSEMOVE;
            msg->param1 = GFX_POINT(MAX(0, ev.motion.x), MAX(0, ev.motion.y));
            return 0;

        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            win = sdl_find(ev.button.windowID);
            msg->param1 = sdl_button(ev.button.button);
            if (win == NULL || msg->param1 == 0)
                break;
            msg->gfx = win->gfx;
            msg->message = ev.type == SDL_MOUSEBUTTONDOWN ? GFX_EV_BTNDOWN : GFX_EV_BTNUP;
            return 0;

        case SDL_MOUSEWHEEL:
            win = sdl_find(ev.wheel.windowID);
            if (win == NULL || ev.wheel.y == 0)
                break;
            msg->gfx = win->gfx;
            msg->message = GFX_EV_MOUSEWHEEL;
            msg->param1 = ev.wheel.y * 3; // Three lines, as on Windows
            return 0;

        case SDL_KEYDOWN:
        case SDL_KEYUP:
            win = sdl_find(ev.key.windowID);
            if (win == NULL)
                break;
            msg->gfx = win->gfx;
            if (sdl_key(&ev.key, win->gfx, msg) == 0)
                return 0;
            break;

        case SDL_TEXTINPUT:
            win = sdl_find(ev.text.windowID);
            // With those keys, sdl_key() already gives the character
            if (win == NULL || SDL_GetModState() & (SDLMOD_LCTRL | SDLMOD_RCTRL | SDLMOD_LGUI | SDLMOD_RGUI))
                break;
            const char *text = ev.text.text;
            while (*text)
                gfx_push(win->gfx, GFX_EV_KEYPRESS, unichar(&text), 0);
            return 1; // Read the queue
        }
    }
    return -1;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

/* Called from another thread */
static Uint32 sdl_timer_tick(Uint32 delay, void *arg)
{
    if (SDL_AtomicCAS(&sdl_tick, 0, 1)) {
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_USEREVENT;
        if (SDL_PushEvent(&ev) != 1)
            SDL_AtomicSet(&sdl_tick, 0);
    }
    return sdl_interval;
}

/* First tick after `delay`, or `interval` if it's zero. Then every `interval`. */
static int gfx_timer_sdl(int delay, int interval)
{
    if (delay < 0 || interval < 0 || sdl_init() != 0)
        return -1;
    if (sdl_timer != 0)
        SDL_RemoveTimer(sdl_timer);
    sdl_timer = 0;
    if (delay == 0 && interval == 0)
        return 0;
    sdl_interval = interval;
    sdl_timer = SDL_AddTimer(delay > 0 ? delay : interval, sdl_timer_tick, NULL);
    return sdl_timer == 0 ? -1 : 1;
}

static int gfx_cursor_sdl(bool show)
{
    return SDL_ShowCursor(show ? SDL_ENABLE : SDL_DISABLE) < 0 ? -1 : 0;
}

static int gfx_caption_sdl(gfx_t *gfx, const char *title, unsigned icon)
{
    if (gfx->close != gfx_close_sdl)
        return -1;
    SDL_SetWindowTitle(((struct sdlwin *)gfx->fd)->window, title);
    return 0;
}

gfx_ctx_t gfx_ctx_sdl = {
    .open = gfx_open_sdl,
    .poll = gfx_poll_sdl,
    .timer = gfx_timer_sdl,
    .cursor = gfx_cursor_sdl,
    .caption = gfx_caption_sdl,
};
