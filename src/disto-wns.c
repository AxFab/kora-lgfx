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
#include <wns.h>
#include "disto.h"
#include "mcrs.h"
#include "llist.h"
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#if defined(__linux__) || defined(__APPLE__)
#include <sys/time.h>
#endif

wns_cnx_t __wnscnx;
int __wnssct = 0;
int __wnsqry = 0;
int __wnsano = 0;
llhead_t __wnsgfx = INIT_LLHEAD;

struct lnwin {
    gfx_t *gfx;
    llnode_t node;
};

/* The pixels of a window (two pictures) are shared by the program and the window
 * manager. The memory is reserved once for the largest size, so a window can be
 * resized without opening it again: macOS refuses to change the size of a shared
 * memory. Pages which are never used cost nothing. */
#define WNS_SHM_SIZE (4096L * 2304 * 4 * 2)

static void wns_shm_name(char *buf, int len, int uid)
{
    snprintf(buf, len, "/wns%08x", uid);
}

gfx_t *__find_win(int uid)
{
    struct lnwin *lnw;
    for ll_each(&__wnsgfx, lnw, struct lnwin, node) {
        if (lnw->gfx->uid == (uint32_t)uid)
            return lnw->gfx;
    }
    return NULL;
}

void __store_win(gfx_t *gfx)
{
    struct lnwin *lnw = malloc(sizeof(struct lnwin));
    lnw->gfx = gfx;
    ll_append(&__wnsgfx, &lnw->node);
}

// -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

int gfx_close_wns(gfx_t *gfx)
{
    struct lnwin *lnw;
    for ll_each(&__wnsgfx, lnw, struct lnwin, node) {
        if (lnw->gfx == gfx) {
            ll_remove(&__wnsgfx, &lnw->node);
            free(lnw);
            break;
        }
    }
    wns_msg_t msg;
    WNS_MSG(msg, WNS_DESTROY, __wnssct, gfx->uid, 0, 0, 0);
    wns_send(&__wnscnx, &msg);
    close(gfx->fd);
    return 0;
}

int gfx_map_wns(gfx_t *gfx)
{
    long size = (long)gfx->pitch * gfx->height;
    if (size <= 0 || size * 2 > WNS_SHM_SIZE)
        return -1;
    void *ptr = mmap(NULL, size * 2, PROT_READ | PROT_WRITE, MAP_SHARED, gfx->fd, 0);
    if (ptr == MAP_FAILED)
        return -1;
    gfx->pixels = ptr;
    gfx->backup = &gfx->pixels[size];
    return 0;
}

int gfx_unmap_wns(gfx_t *gfx)
{
    // Those are swapped by gfx_flip()
    munmap(MIN(gfx->pixels, gfx->backup), (long)gfx->pitch * gfx->height * 2);
    return 0;
}

int gfx_flip2_wns(gfx_t *gfx, gfx_clip_t *clip)
{
    void *top = gfx->pixels > gfx->backup ? gfx->pixels : gfx->backup;
    void *btm = gfx->pixels > gfx->backup ? gfx->backup : gfx->pixels;
    gfx->pixels = clip ? top : btm;
    gfx->backup = clip ? btm : top;
    return 0;
}

int gfx_flip_wns(gfx_t *gfx, gfx_clip_t *clip)
{
    wns_msg_t msg;
    gfx_clip_t rect;
    rect.left = clip ? clip->left : 0;
    rect.top = clip ? clip->top : 0;
    rect.right = clip ? clip->right : gfx->width;
    rect.bottom = clip ? clip->bottom : gfx->height;
    int off = gfx->pixels > gfx->backup ? 1 : 0;
    WNS_MSG(msg, WNS_FLIP, __wnssct, gfx->uid, GFX_POINT(rect.left, rect.top), GFX_POINT(rect.right, rect.bottom), off);
    wns_send(&__wnscnx, &msg);
    uint8_t *tmp = gfx->pixels;
    gfx->pixels = gfx->backup;
    gfx->backup = tmp;
    // The program might draw only a part of the next picture
    memcpy(gfx->pixels, gfx->backup, (long)gfx->pitch * gfx->height);
    return 0;
}

int gfx_resize_wns(gfx_t *gfx)
{
    wns_msg_t msg;
    WNS_MSG(msg, WNS_RESIZE, __wnssct, gfx->uid, gfx->width, gfx->height, 0);
    wns_send(&__wnscnx, &msg);
    return 0;
}

int __gfx_wns_response(wns_msg_t *msg, int expect)
{
    for (;;) {
        if (wns_recv(&__wnscnx, msg) < 0)
            return -1;
        if (msg->request == WNS_NACK)
            return -1;
        if (msg->request == expect)
            return 0;
        // TODO -- Are we loosing events ?
    }
}

int gfx_open_wns(gfx_t *gfx)
{
    wns_msg_t msg;
    if (__wnssct == 0) {
        if (wns_connect(&__wnscnx) != 0)
            return -1;
#if defined(__linux__) || defined(__APPLE__)
        // Don't wait forever if there is no window manager
        struct timeval timeout = { 2, 0 };
        setsockopt(__wnscnx.sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
        WNS_MSG(msg, WNS_HELLO, 0, 0, 0, 0, 0);
        wns_send(&__wnscnx, &msg);

        if (__gfx_wns_response(&msg, WNS_ACK) != 0) {
            close(__wnscnx.sock);
            return -1;
        }
#if defined(__linux__) || defined(__APPLE__)
        timeout.tv_sec = 0;
        setsockopt(__wnscnx.sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
        __wnssct = msg.secret;
    }

    WNS_MSG(msg, WNS_OPEN, __wnssct, 0, gfx->width, gfx->height, 0);
    wns_send(&__wnscnx, &msg);

    if (__gfx_wns_response(&msg, WNS_WINDOW) != 0)
        return -1;

    char tmp[16];
    wns_shm_name(tmp, 16, msg.winhdl);
    gfx->fd = shm_open(tmp, O_RDWR, 0);
    if (gfx->fd == -1)
        return -1;
    gfx->width = msg.param;
    gfx->height = msg.param2;
    gfx->pitch = gfx->width * 4;
    gfx->uid = msg.winhdl;
    __store_win(gfx);
    gfx->map = gfx_map_wns;
    gfx->unmap = gfx_unmap_wns;
    gfx->flip = gfx_flip_wns;
    gfx->resize = gfx_resize_wns;
    gfx->close = gfx_close_wns;
    return 0;
}

static int gfx_close2_wns(gfx_t *gfx)
{
    char tmp[16];
    wns_shm_name(tmp, 16, gfx->uid);
    close(gfx->fd);
    shm_unlink(tmp);
    return 0;
}

/* Used by the window manager, to create the window of a program */
LIBAPI gfx_t *gfx_create_wns(int width, int height, int uid)
{
    char tmp[16];
    gfx_t *gfx = calloc(1, sizeof(gfx_t));
    if (gfx == NULL)
        return NULL;
    wns_shm_name(tmp, 16, uid);
    shm_unlink(tmp); // Might be left by a window manager which crashed
    gfx->fd = shm_open(tmp, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (gfx->fd == -1) {
        free(gfx);
        return NULL;
    }
    gfx->seat = calloc(1, sizeof(gfx_seat_t));
    if (gfx->seat == NULL || ftruncate(gfx->fd, WNS_SHM_SIZE) != 0) {
        gfx->uid = uid;
        gfx_close2_wns(gfx);
        free(gfx->seat);
        free(gfx);
        return NULL;
    }
    gfx->width = width;
    gfx->height = height;
    gfx->pitch = gfx->width * 4;
    gfx->uid = uid;
    gfx->map = gfx_map_wns;
    gfx->unmap = gfx_unmap_wns;
    gfx->flip = gfx_flip2_wns;
    gfx->close = gfx_close2_wns;
    return gfx;
}

// -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=

int gfx_poll_wns(gfx_msg_t *msg)
{
    if (__wnssct == 0)
        return -1;

    for (;;) {
        wns_msg_t wmsg;
        if (wns_recv(&__wnscnx, &wmsg) < 0)
            return -1;
        memset(msg, 0, sizeof(gfx_msg_t));
        switch (wmsg.request) {
        case WNS_TICK:
            msg->message = GFX_EV_TIMER;
            msg->gfx = __find_win(wmsg.winhdl);
            msg->param1 = wmsg.param;
            return 0;
        case WNS_MOUSE:
            msg->message = GFX_EV_MOUSEMOVE;
            msg->gfx = __find_win(wmsg.winhdl);
            msg->param1 = wmsg.param;
            return 0;
        case WNS_EVENT:
            msg->message = wmsg.param;
            msg->gfx = __find_win(wmsg.winhdl);
            msg->param1 = wmsg.param2;
            msg->param2 = wmsg.param3;
            return 0;
        default:
            break;
        }
    }
}

int gfx_timer_wns(int delay, int interval)
{
    if (__wnssct == 0)
        return -1;

    wns_msg_t msg;
    WNS_MSG(msg, WNS_TIMER, __wnssct, delay, interval, 0, 0);
    wns_send(&__wnscnx, &msg);
    if (__gfx_wns_response(&msg, WNS_ACK) != 0)
        return -1;
    return msg.param;
}

static int gfx_caption_wns(gfx_t *gfx, const char *title, unsigned icon)
{
    wns_caption_t cap;
    if (gfx->close != gfx_close_wns)
        return -1;
    memset(&cap, 0, sizeof(cap));
    WNS_MSG(cap.msg, WNS_CAPTION, __wnssct, gfx->uid, icon, 0, 0);
    size_t len = strlen(title);
    if (len >= WNS_TITLE_MAX) {
        // Don't cut on the middle of a character
        for (len = WNS_TITLE_MAX - 1; len > 0 && (title[len] & 0xc0) == 0x80;)
            --len;
    }
    memcpy(cap.title, title, len);
    int ret = sendto(__wnscnx.sock, (char *)&cap, sizeof(cap), 0, &__wnscnx.remote, __wnscnx.rlen);
    return ret == sizeof(cap) ? 0 : -1;
}

gfx_ctx_t gfx_ctx_wns = {
    .open = gfx_open_wns,
    .poll = gfx_poll_wns,
    .timer = gfx_timer_wns,
    .caption = gfx_caption_wns,
};
