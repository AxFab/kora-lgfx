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
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include "gfx.h"
#include "../mcrs.h"
#include "../disto.h"
#include <errno.h>
#include <bits/xtime.h>

typedef struct gfx_eventmsg gfx_eventmsg_t;

PACK(struct gfx_eventmsg {
    uint16_t message;
    uint16_t window;
    uint32_t param1;
    uint32_t param2;
});

/* Without compositor, the program draws on the seat and reads its inputs. Same
 * commands as on include/kernel/seat.h of the kernel. */
#define SEAT_PATH "/dev/seat0"
#define SEAT_SIZE 0x8101
#define SEAT_DAMAGE 0x8102
#define SEAT_GIVE 0x8103
#define SEAT_LEAVE 0x8104
#define SEAT_TIMEOUT 0x8105

/* The high bits of a key are the modifiers, gfx_handle() follows them itself */
#define KEY_CODE_MASK 0x7F
#define KEY_CODE_F4 0x3E
#define KEY_STATUS_ALT (0x10 << 16)

int gfx_clipboard_copy(const char *buf, int len)
{
    ((void)buf);
    ((void)len);
    return 0;
}

int gfx_clipboard_paste(char *buf, int len)
{
    ((void)buf);
    ((void)len);
    return 0;
}


/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */


/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

#define CURSOR_W 12
#define CURSOR_H 19

typedef struct gfx_screen gfx_screen_t;
struct gfx_screen {
    gfx_t *gfx;
    int width;
    int height;
    bool shown;   // Something has been drawn
    bool pointer; // The mouse moved at least once
    int mouse_x;
    int mouse_y;
    uint32_t under[CURSOR_W * CURSOR_H]; // Pixels hidden by the pointer
    gfx_screen_t *next;
};

static gfx_screen_t *screens = NULL;
static uint32_t auto_uid = 0;

static bool cursor_hidden = false; // The program draws its own pointer

static int input_fd = -1;
static uint32_t input_uid = 0;
static gfx_screen_t *input_owner = NULL; // The inputs are given by this screen
static int input_timeout = 0; // Longest wait, as known by the kernel

static xtime_t timer_next = 0; // Zero when the timer is stopped
static xtime_t timer_interval = 0;

static gfx_screen_t *screen_from_uid(uint32_t uid)
{
    gfx_screen_t *scr = screens;
    while (scr != NULL && scr->gfx->uid != uid)
        scr = scr->next;
    return scr;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static const char *cursor[CURSOR_H] = {
    "X           ",
    "XX          ",
    "X.X         ",
    "X..X        ",
    "X...X       ",
    "X....X      ",
    "X.....X     ",
    "X......X    ",
    "X.......X   ",
    "X........X  ",
    "X.........X ",
    "X......XXXXX",
    "X...X..X    ",
    "X..XX..X    ",
    "X.X  X..X   ",
    "XX   X..X   ",
    "X     X..X  ",
    "      X..X  ",
    "       XX   ",
};

/* Nobody else draws the pointer of the mouse on the screen. The picture has it
 * only while it's copied, so the program never sees it. */
static void cursor_draw(gfx_screen_t *scr)
{
    gfx_t *gfx = scr->gfx;
    for (int i = 0; i < CURSOR_H && scr->mouse_y + i < gfx->height; ++i) {
        uint32_t *row = (uint32_t *)&gfx->pixels[(scr->mouse_y + i) * gfx->pitch];
        for (int j = 0; j < CURSOR_W && scr->mouse_x + j < gfx->width; ++j) {
            uint32_t *px = &row[scr->mouse_x + j];
            scr->under[i * CURSOR_W + j] = *px;
            if (cursor[i][j] != ' ')
                *px = cursor[i][j] == 'X' ? 0xff000000 : 0xffffffff;
        }
    }
}

static void cursor_erase(gfx_screen_t *scr)
{
    gfx_t *gfx = scr->gfx;
    for (int i = 0; i < CURSOR_H && scr->mouse_y + i < gfx->height; ++i) {
        uint32_t *row = (uint32_t *)&gfx->pixels[(scr->mouse_y + i) * gfx->pitch];
        for (int j = 0; j < CURSOR_W && scr->mouse_x + j < gfx->width; ++j) {
            if (cursor[i][j] != ' ')
                row[scr->mouse_x + j] = scr->under[i * CURSOR_W + j];
        }
    }
}

/* Copy a part of the picture on the screen */
static int screen_damage(gfx_screen_t *scr, int left, int top, int right, int bottom)
{
    left = MAX(0, left);
    top = MAX(0, top);
    right = MIN(scr->gfx->width, right);
    bottom = MIN(scr->gfx->height, bottom);
    if (left >= right || top >= bottom)
        return 0;
    bool pointer = scr->pointer && !cursor_hidden;
    if (pointer)
        cursor_draw(scr);
    int ret = fcntl(scr->gfx->fd, SEAT_DAMAGE, GFX_POINT(left, top), GFX_POINT(right - left, bottom - top));
    if (pointer)
        cursor_erase(scr);
    return ret;
}

/* Move the pointer, the program doesn't have to draw again */
static void cursor_move(gfx_screen_t *scr, int x, int y)
{
    int old_x = scr->mouse_x;
    int old_y = scr->mouse_y;
    bool moved = scr->pointer;
    scr->pointer = true;
    scr->mouse_x = x;
    scr->mouse_y = y;
    if (!scr->shown || scr->gfx->pixels == NULL || cursor_hidden)
        return;
    screen_damage(scr, x, y, x + CURSOR_W, y + CURSOR_H);
    if (moved)
        screen_damage(scr, old_x, old_y, old_x + CURSOR_W, old_y + CURSOR_H);
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

static int gfx_map_kora(gfx_t *gfx)
{
    size_t lg = gfx->pitch * gfx->height;
    void *ptr = mmap(NULL, lg, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, gfx->fd, 0);
    if (ptr == NULL || ptr == (void *) - 1)
        return -1;
    gfx->pixels = ptr;
    return 0;
}

static int gfx_unmap_kora(gfx_t *gfx)
{
    munmap(gfx->pixels, gfx->pitch * gfx->height);
    gfx->pixels = NULL;
    return 0;
}

/* Show what has been drawn on this area, or all the picture. The kernel copies
 * it, so we can draw again at once. */
static int gfx_flip_kora(gfx_t *gfx, gfx_clip_t *clip)
{
    if (gfx->pixels == NULL)
        return -1;
    gfx_screen_t *scr = screen_from_uid(gfx->uid);
    if (!scr->shown || clip == NULL) {
        scr->shown = true;
        return screen_damage(scr, 0, 0, gfx->width, gfx->height);
    }
    return screen_damage(scr, clip->left, clip->top, clip->right, clip->bottom);
}

/* The size of the screen can't be changed */
static int gfx_resize_kora(gfx_t *gfx)
{
    gfx_screen_t *scr = screen_from_uid(gfx->uid);
    gfx->width = scr->width;
    gfx->height = scr->height;
    gfx->pitch = ALIGN_UP(gfx->width * 4, 4);
    return 0;
}

static int gfx_close_kora(gfx_t *gfx)
{
    gfx_screen_t **ptr = &screens;
    while (*ptr != NULL && (*ptr)->gfx != gfx)
        ptr = &(*ptr)->next;
    gfx_screen_t *scr = *ptr;
    if (scr == NULL)
        return -1;
    *ptr = scr->next;
    if (input_owner == scr) {
        input_fd = -1;
        input_owner = NULL;
    }
    free(scr);
    close(gfx->fd);
    gfx->fd = -1;
    return 0;
}

int gfx_open_device(gfx_t *gfx, const char *path)
{
    gfx_screen_t *scr = calloc(1, sizeof(gfx_screen_t));
    if (scr == NULL)
        return -1;
    gfx->fd = open(path, O_RDWR);
    if (gfx->fd == -1) {
        free(scr);
        return -1;
    }
    int size = fcntl(gfx->fd, SEAT_SIZE);
    if (size == -1) {
        close(gfx->fd);
        gfx->fd = -1;
        free(scr);
        return -1;
    }
    gfx->width = scr->width = GFX_POINT_X(size);
    gfx->height = scr->height = GFX_POINT_Y(size);
    gfx->pitch = ALIGN_UP(gfx->width * 4, 4);
    gfx->uid = ++auto_uid;
    gfx->map = gfx_map_kora;
    gfx->unmap = gfx_unmap_kora;
    gfx->flip = gfx_flip_kora;
    gfx->resize = gfx_resize_kora;
    gfx->close = gfx_close_kora;
    scr->gfx = gfx;
    scr->next = screens;
    screens = scr;
    if (input_fd == -1) {
        input_fd = gfx->fd;
        input_uid = gfx->uid;
        input_owner = scr;
        input_timeout = 0;
    }
    return 0;
}

/* The seat which gives the screen also gives the inputs */
LIBAPI int gfx_open_input(const char *path, int uid)
{
    gfx_context("kora");
    if (input_fd == -1) {
        input_fd = open(path, O_RDONLY);
        input_timeout = 0;
    }
    input_uid = uid;
    return input_fd == -1 ? -1 : 0;
}

/* TODO - Ask first a window to the compositor. Without it, the window takes the
 * whole screen, whatever the size requested: the program gets a resize event. */
static int gfx_open_kora(gfx_t *gfx)
{
    if (screens != NULL)
        return -1; // The screen is already used
    if (gfx_open_device(gfx, SEAT_PATH) != 0)
        return -1;
    gfx_push(gfx, GFX_EV_RESIZE, GFX_POINT(gfx->width, gfx->height), 0);
    return 0;
}

/* -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-= */

/* Late ticks are merged */
static bool timer_elapsed(void)
{
    if (timer_next == 0)
        return false;
    xtime_t now = xtime_read(XTIME_CLOCK);
    if (now < timer_next)
        return false;
    timer_next = timer_interval == 0 ? 0 : MAX(timer_next + timer_interval, now);
    return true;
}

/* Don't wait for the inputs longer than the next tick */
static int timer_limit(void)
{
    int timeout = 0;
    if (timer_next != 0) {
        xtime_t delay = timer_next - xtime_read(XTIME_CLOCK);
        timeout = delay <= 0 ? 1 : (int)MIN(delay / 1000 + 1, 60000);
    }
    if (timeout == input_timeout)
        return 0;
    input_timeout = timeout;
    return fcntl(input_fd, SEAT_TIMEOUT, timeout);
}

/* Returns zero for a message, 1 if there is nothing for the program, -1 on error */
static int gfx_poll_kora(gfx_msg_t *msg)
{
    gfx_eventmsg_t emsg;
    if (input_fd == -1)
        return -1;
    memset(&emsg, 0, sizeof(emsg));
    if (timer_elapsed())
        emsg.message = GFX_EV_TIMER;
    else {
        if (timer_limit() != 0)
            return -1;
        int ret = read(input_fd, (char *)&emsg, sizeof(emsg));
        if (ret < 0 && errno == ETIMEDOUT)
            return 1;
        if (ret <= 0)
            return -1;
        if (ret != sizeof(emsg))
            return 1;
    }

    gfx_screen_t *scr = screen_from_uid(emsg.window ? emsg.window : input_uid);
    msg->message = emsg.message;
    msg->window = emsg.window;
    msg->param1 = emsg.param1;
    msg->param2 = emsg.param2;
    msg->gfx = scr ? scr->gfx : NULL;

    switch (emsg.message) {
    case GFX_EV_KEYDOWN:
        // A window on the whole screen has no button to close it
        if ((emsg.param1 & KEY_CODE_MASK) == KEY_CODE_F4 && emsg.param1 & KEY_STATUS_ALT) {
            msg->message = GFX_EV_QUIT;
            break;
        }
        /* fall through */
    case GFX_EV_KEYUP:
        msg->param1 = emsg.param1 & KEY_CODE_MASK;
        break;
    case GFX_EV_MOUSEMOVE:
        if (scr != NULL) {
            int x = MIN(GFX_POINT_X(emsg.param1), (unsigned)scr->width - 1);
            int y = MIN(GFX_POINT_Y(emsg.param1), (unsigned)scr->height - 1);
            cursor_move(scr, x, y);
            msg->param1 = GFX_POINT(x, y);
        }
        break;
    }
    return 0;
}

/* First tick after `delay`, or `interval` if it's zero. Then every `interval`.
 * Both are in milliseconds. */
static int gfx_timer_kora(int delay, int interval)
{
    if (delay < 0 || interval < 0)
        return -1;
    timer_next = 0;
    timer_interval = MSEC_TO_USEC(interval);
    if (delay == 0 && interval == 0)
        return 0;
    timer_next = xtime_read(XTIME_CLOCK) + MSEC_TO_USEC(delay > 0 ? delay : interval);
    return 1;
}

static int gfx_seat_kora(int pid)
{
    if (input_fd == -1)
        return -1;
    return pid != 0 ? fcntl(input_fd, SEAT_GIVE, pid) : fcntl(input_fd, SEAT_LEAVE, 0);
}

static int gfx_cursor_kora(bool show)
{
    cursor_hidden = !show;
    for (gfx_screen_t *scr = screens; scr != NULL; scr = scr->next) {
        if (scr->shown && scr->pointer && scr->gfx->pixels != NULL)
            screen_damage(scr, scr->mouse_x, scr->mouse_y, scr->mouse_x + CURSOR_W, scr->mouse_y + CURSOR_H);
    }
    return 0;
}

gfx_ctx_t gfx_ctx_kora = {
    .open = gfx_open_kora,
    .poll = gfx_poll_kora,
    .timer = gfx_timer_kora,
    .seat = gfx_seat_kora,
    .cursor = gfx_cursor_kora,
};
