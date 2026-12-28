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
#define SDL_MAIN_HANDLED
#include <SDL.h>
#undef KMOD_CTRL
#undef KMOD_SHIFT
#undef KMOD_ALT
#undef KMOD_GUI
#include "gfx.h"
#include "ck.h"

/* Test of the back-end SDL, without display: the events are sent to SDL as if
 * they came from the system. */

static Uint32 window_id;

static void push_key(int down, SDL_Scancode code, int sym, int mod)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    ev.key.windowID = window_id;
    ev.key.keysym.scancode = code;
    ev.key.keysym.sym = sym;
    ev.key.keysym.mod = mod;
    SDL_PushEvent(&ev);
}

/* A text can't be sent with SDL_PushEvent(): "sdl2-compat", the SDL2 of Homebrew,
 * crashes on it. So we send another event, replaced when the back-end reads it. */
#define TEXT_EVENT (SDL_USEREVENT + 1)

static void push_text(const char *text)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = TEXT_EVENT;
    ev.user.windowID = window_id;
    ev.user.data1 = (void *)text;
    SDL_PushEvent(&ev);
}

/* Used by the back-end instead of the function of SDL */
int SDL_WaitEvent(SDL_Event *ev)
{
    if (!SDL_WaitEventTimeout(ev, 5000)) // Nothing should take so long
        return 0;
    if (ev->type == TEXT_EVENT) {
        const char *text = ev->user.data1;
        memset(ev, 0, sizeof(*ev));
        ev->type = SDL_TEXTINPUT;
        ev->text.windowID = window_id;
        strncpy(ev->text.text, text, sizeof(ev->text.text) - 1);
    }
    return 1;
}

/* Wait for a message, the others can come from SDL when the window opens */
static int wait_for(int message, gfx_msg_t *msg)
{
    for (int i = 0; i < 20; ++i) {
        if (gfx_poll(msg) != 0)
            return -1;
        gfx_handle(msg);
        if (msg->message == (uint32_t)message)
            return msg->param1;
    }
    return -1;
}

int main()
{
    gfx_msg_t msg;
    SDL_Event ev;
    char buf[32];
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    setenv("SDL_RENDER_DRIVER", "software", 1);

    // Twice, as everything is released with the last window
    for (int k = 0; k < 2; ++k) {
        gfx_t *win = gfx_create_window(64, 32);
        ck_ok(win != NULL);
        if (win == NULL)
            break;
        window_id = win->uid;

        // The pixels
        ck_ok(gfx_map(win) != NULL);
        gfx_fill(win, 0xff336699, GFX_NOBLEND, NULL);
        ck_eq(gfx_flip(win, NULL), 0);
        SDL_Renderer *rdr = SDL_GetRenderer(SDL_GetWindowFromID(window_id));
        uint32_t *copy = calloc(64 * 32, 4);
        ck_eq(SDL_RenderReadPixels(rdr, NULL, SDL_PIXELFORMAT_ARGB8888, copy, 64 * 4), 0);
        ck_eq(copy[0], 0xff336699);
        ck_eq(copy[64 * 32 - 1], 0xff336699);
        free(copy);

        // The keyboard
        push_key(1, SDL_SCANCODE_A, 'q', 0);
        push_text("q");
        push_key(0, SDL_SCANCODE_A, 'q', 0);
        ck_eq(wait_for(GFX_EV_KEYDOWN, &msg), 0x1e);
        ck_eq(wait_for(GFX_EV_KEYPRESS, &msg), 'q');
        ck_eq(wait_for(GFX_EV_KEYUP, &msg), 0x1e);
        push_text("\xc3\xa9\xe2\x82\xac");
        ck_eq(wait_for(GFX_EV_KEYPRESS, &msg), 0xe9);
        ck_eq(wait_for(GFX_EV_KEYPRESS, &msg), 0x20ac);
        push_key(1, SDL_SCANCODE_RETURN, SDLK_RETURN, 0);
        ck_eq(wait_for(GFX_EV_KEYPRESS, &msg), '\n');
        push_key(1, SDL_SCANCODE_C, 'c', 0x40); // Left control
        ck_eq(wait_for(GFX_EV_KEYPRESS, &msg), 'c');
        ck_eq(msg.param2, 1);

        // The mouse
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_MOUSEMOTION;
        ev.motion.windowID = window_id;
        ev.motion.x = 12;
        ev.motion.y = 7;
        SDL_PushEvent(&ev);
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_MOUSEBUTTONDOWN;
        ev.button.windowID = window_id;
        ev.button.button = SDL_BUTTON_RIGHT;
        SDL_PushEvent(&ev);
        ck_eq(wait_for(GFX_EV_BTNDOWN, &msg), 2);
        ck_eq(win->seat->mouse_x, 12);
        ck_eq(win->seat->mouse_y, 7);

        // The size
        SDL_SetWindowSize(SDL_GetWindowFromID(window_id), 80, 48);
        ck_eq(wait_for(GFX_EV_RESIZE, &msg), GFX_POINT(80, 48));
        ck_eq(win->width, 80);
        ck_ok(gfx_map(win) != NULL);
        gfx_fill(win, 0xff112233, GFX_NOBLEND, NULL);
        ck_eq(gfx_flip(win, NULL), 0);

        // The clipboard
        ck_eq(gfx_clipboard_copy("Kora!!", 4), 4);
        ck_eq(gfx_clipboard_paste(buf, sizeof(buf)), 4);
        ck_ok(strcmp(buf, "Kora") == 0);
        ck_eq(gfx_clipboard_paste(buf, 4), 0); // Too small

        // The timer, 20 ms then every 10 ms
        Uint32 start = SDL_GetTicks();
        gfx_timer(20, 10);
        for (int i = 0; i < 5; ++i)
            ck_ok(wait_for(GFX_EV_TIMER, &msg) >= 0);
        ck_ok(SDL_GetTicks() - start >= 50);
        gfx_timer(0, 0);

        ev.type = SDL_QUIT;
        SDL_PushEvent(&ev);
        ck_ok(wait_for(GFX_EV_QUIT, &msg) >= 0);
        gfx_destroy(win);
        ck_eq(SDL_WasInit(SDL_INIT_VIDEO), 0);
    }
    return ck_result("cksdl");
}
