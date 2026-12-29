# CLAUDE.md — Kora lgfx

This file explains how the `kora-lgfx` repository works: what the library
does, how it is built and tested, and what is missing or fragile.

## Overview

`lgfx` (`libgfx.so`) is a small C library to open a window, draw pixels in
memory and read the events of the keyboard, the mouse and a timer. It is the
only library Kora programs need for graphics: `krish` (terminal), `gum`
(widgets), `kora-desktop` (window manager), `calc` and `mine-sweeper`
(`kora-utils/src/ui`) use it.

Everything is drawn by the CPU, in 32 bits ARGB (`0xAARRGGBB`). There is no
widget, no GPU, no layout. The same API is available on each platform, only the
back-end changes, and it is chosen **at build time** with `disto=`.

License: GNU Affero GPL v3.

## Layout

```
include/gfx.h           # The whole public API
include/keycodes.h      # KEY_* and KMOD_*, values of the keyboard messages
include/font-awesome-5.h  # Unicode values of the icons
include/wns.h           # Messages of the window server (UDP, experimental)
src/surface.c           # Create/open/destroy surfaces, load/save images, choice of the back-end
src/map.c               # gfx_map, gfx_unmap, gfx_flip, gfx_resize
src/events.c            # gfx_poll, gfx_handle, gfx_push (queue), gfx_timer
src/keyboard.c          # Scan-code to character, dead keys (latin-1 file!)
src/blit.c              # Fill, copy, scale, blending
src/text.c              # UTF-8, fonts and text, independent of the font format
src/ft-bitfont.c        # Built-in bitmap fonts, 8x8 to 8x15, ASCII only
src/img-bmp.c img-targa.c   # Images without dependency
src/disto-wns.c         # Client of the window server
src/addons/ft-freetype.c    # TrueType fonts  (use_ft=y)
src/addons/img-png.c        # PNG images, read only (use_png=y)
src/addons/disto-*.c        # The back-ends, only one is compiled
tests/                  # cklgfx (drawing, images, events), cksdl (back-end SDL)
```

## Life of a window

```c
gfx_t *win = gfx_create_window(640, 480);
gfx_msg_t msg;
gfx_timer(0, 50);                   // First delay, then interval, in ms
while (gfx_poll(&msg) == 0) {
    gfx_handle(&msg);               // Needed: updates win->seat, the size, the keys
    if (msg.message == GFX_EV_QUIT)
        break;
    if (msg.message == GFX_EV_TIMER && dirty) {
        gfx_map(win);               // win->pixels4 becomes usable
        gfx_fill(win, 0xff202020, GFX_NOBLEND, NULL);
        gfx_flip(win, NULL);        // Show it, NULL or the area which changed
    }
}
gfx_destroy(win);
```

- `gfx_poll()` first reads the internal queue (`gfx_push`), then asks the
  back-end and waits. `gfx_handle()` turns `GFX_EV_KEYDOWN` into
  `GFX_EV_KEYPRESS` messages, using the layout of `win->seat`.
- `GFX_EV_KEYDOWN/UP`: `param1` = PC scan-code (same values as Linux evdev).
  `GFX_EV_KEYPRESS`: `param1` = Unicode character or `KEY_*`, `param2` =
  modifiers (1 is ctrl).
- `GFX_EV_MOUSEMOVE`, `GFX_EV_RESIZE`: `param1` packs two values, read them
  with `GFX_POINT_X/Y`.
- Buttons are bits: 1 left, 2 right, 4 middle.
- After a `GFX_EV_RESIZE` the pixels are unmapped: call `gfx_map()` again
  before drawing, never keep `win->pixels` between two frames.
- `gfx_clip_t` is `left, right, top, bottom` (that order), right and bottom
  excluded. A `NULL` clip is the whole surface. Everything outside is ignored.
- A row is `pitch` bytes, not `width * 4`.
- The position of a text is its baseline. `gfx_write()` keeps the background,
  `gfx_glyph()` paints it with the bitmap fonts.

## Back-ends (`disto=`)

A back-end is a `gfx_ctx_t` with `open`, `poll` and `timer`. `open` fills the
callbacks of the `gfx_t` (`map`, `unmap`, `flip`, `resize`, `close`). The file
must also give `gfx_open_device`, `gfx_open_input` and the clipboard functions.

| disto | Platform | State |
|---|---|---|
| `sdl` | macOS (default), Linux | Works: window, keyboard of the user, mouse, wheel, resize, timer, clipboard |
| `bmp` | anywhere, no display | Works, for the tests: events on stdin, picture in `win.bmp` |
| `kora` | Kora (default elsewhere) | Works on the whole screen: keyboard, mouse, pointer, timer. No window without compositor yet |
| `mcvs` | Windows | Not tested recently |
| `x11` | Linux | Broken: the window stays empty and the events are ignored. Use `sdl` |

Commands read by `bmp` on the standard input, one per line: `KEY x` (`S+x`
shift, `C+x` ctrl, `e!` return), `MOUSE x y`, `BTNDOWN n`, `BTNUP n`, `RESIZE w h`,
`TIMER`, `DELAY`, `QUIT`. The end of the file is `QUIT`.

With SDL, windows must be used from the main thread (mandatory on macOS). The
characters come from the system, so the keyboard layout of the user is
respected; on the other back-ends the only layout is US international.

On Kora, `gfx_create_window()` opens `/dev/seat0`: the screen, the keyboard and
the mouse. `gfx_flip()` copies the area of the clip on the screen, the back-end
adds the pointer of the mouse. `gfx_give_seat(pid)` gives the seat to another
program, `gfx_leave_seat()` gives it back to the previous one without closing the
window. The program receives `GFX_EV_SEAT` when it gets the seat (1) or loses it
(0), its picture is kept meanwhile. The timer is only a limit on the time spent
to wait for the inputs. Alt+F4 sends `GFX_EV_QUIT`. To try a program under QEMU, use
`scripts/run-app.sh calc` of `kora-kernel`.

`LGFX_CONTEXT=wns` displays any program in a window of `kora-desktop/winmgr`
instead of the back-end built in the library (macOS and Linux). The pictures are
in a shared memory whose size is fixed at creation, as macOS can't resize it.
`gfx_show_cursor(false)` hides the pointer of the back-end, for a program which
draws its own, such as `winmgr`.

`poll` returns 0 with a message, 1 to read the queue or to try again, and -1 on
an error: `gfx_poll()` gives it to the program, which must stop.

## Build

```bash
make                    # lib/libgfx.so (and libgfx.dylib on macOS)
make disto=bmp          # Another back-end, use another build folder
make check              # Tests, under valgrind when it's installed
make install prefix=DIR # Library, headers and pkg-config file
```

| Variable | Default |
|---|---|
| `disto` | `sdl` on macOS, `kora` elsewhere |
| `use_ft` | `y` for Kora, else when `pkg-config` finds `freetype2` |
| `use_png` | when `pkg-config` finds `libpng` |

macOS: `brew install sdl2 freetype libpng pkg-config`.

The objects don't depend on `disto` or `use_*`: change them in another folder
(`make -f /path/to/kora-lgfx/Makefile disto=bmp`) or run `make clean` first.

To build the programs which use it:

```bash
make install prefix=/tmp/kora-ui
make -f ../kora-utils/Makefile sysdir=/tmp/kora-ui calc mine-sweeper
```

`make/*.mk`, `make/host.sh` and `configure` are copies of `koraos/make/`: edit
the reference and run `koraos/sync-common.sh`, never the copies.

## Fonts

`gfx_font(NULL, ...)` gives the bitmap font. With a family name, FreeType looks
for it, then for the same family in regular, then for a common font, and the
bitmap font is the last resort: the result isn't `NULL` for a missing font.

The folders of the system and of the user (`~/Library/Fonts` on macOS) are read
once, with their sub-folders. `LGFX_FONTS` gives another folder, searched first. `mine-sweeper` needs "Font Awesome 5 Free"
from `kora-desktop/resx/fonts`, without it the icons are empty squares.

## Tests

- `cklgfx`: colours, fill, blit and scale outside of the surface, UTF-8, fonts,
  BMP/TGA/PNG (with truncated and wrong files), queue, resize, dead keys, and a
  complete scenario on the back-end `bmp`.
- `cksdl` (only with `disto=sdl`): sends SDL events with the SDL driver `dummy`,
  so no window is shown. The SDL2 of Homebrew is `sdl2-compat` (over SDL3), it
  crashes when a text event is pushed: `push_text()` avoids it.

A new check uses `ck_ok(condition)` or `ck_eq(value, expected)` of `tests/ck.h`.
Not covered: the back-ends `kora`, `x11` and `mcvs`, the window server.

## Known problems

- `disto-kora.c`: without compositor a window takes the whole screen, whatever
  the size requested, and only one can be opened.
- `gfx_set_caption`, `gfx_title`, `gfx_icon`, `gfx_set_position` and
  `gfx_position` are declared but don't exist.
- `gfx_t.fd` is a `long` which holds pointers: wrong on 64 bits Windows.
- One timer for the whole program, one thread for the events.
- No high resolution: the picture is enlarged on a Retina screen.
- Only BMP can be saved.

## Conventions

C99, 4 spaces, `lower_case` names with the prefix `gfx_`, `LIBAPI` on the public
functions, `static` on the others. clang on macOS refuses implicit declarations
and mixed pointers: keep the build free of warnings.
