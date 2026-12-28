#      This file is part of the KoraOS project.
#  Copyright (C) 2015-2021  <Fabien Bavent>
#
#  This program is free software: you can redistribute it and/or modify
#  it under the terms of the GNU Affero General Public License as
#  published by the Free Software Foundation, either version 3 of the
#  License, or (at your option) any later version.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU Affero General Public License for more details.
#
#  You should have received a copy of the GNU Affero General Public License
#  along with this program.  If not, see <http://www.gnu.org/licenses/>.
# -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
topdir ?= $(shell readlink -f $(dir $(word 1,$(MAKEFILE_LIST))))
gendir ?= $(shell pwd)

include $(topdir)/make/global.mk
srcdir = $(topdir)/src

all: libgfx

install: $(prefix)/lib/libgfx.so install-headers

include $(topdir)/make/build.mk
include $(topdir)/make/check.mk
include $(topdir)/make/targets.mk

CFLAGS ?= -Wall -Wextra -Wno-unused-parameter -ggdb

# -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

# Back-end of the windows: kora, x11, sdl, bmp (without display) or mcvs
ifeq ($(target_os),darwin)
disto ?= sdl
endif
disto ?= kora
use_png ?= $(shell $(PKC) --exists libpng && echo 'y')
ifeq ($(target_os),kora)
use_ft ?= y
endif
use_ft ?= $(shell $(PKC) --exists freetype2 && echo 'y')

# -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
SRCS_l += $(wildcard $(srcdir)/*.c)
SRCS_l += $(srcdir)/addons/disto-$(disto).c


CFLAGS_l += $(CFLAGS)
CFLAGS_l += -I$(topdir)/include
CFLAGS_l += -fPIC -D_DISTO_$(disto)

ifneq ($(sysdir),)
CFLAGS_l += -I$(sysdir)/include
LFLAGS_l += -L$(sysdir)/lib
ifeq ($(target_os),darwin)
LFLAGS_l += -Wl,-rpath,$(sysdir)/lib
else
LFLAGS_l += -Wl,-rpath-link,$(sysdir)/lib
endif
endif

LFLAGS_l += -lm


ifeq ($(use_png),y)
SRCS_l += $(srcdir)/addons/img-png.c
CFLAGS_l += -D__USE_PNG
CFLAGS_l += $(shell $(PKC) --cflags libpng 2> /dev/null)
LFLAGS_l += $(or $(shell $(PKC) --libs libpng 2> /dev/null),-lpng)
endif

ifeq ($(use_ft),y)
SRCS_l += $(srcdir)/addons/ft-freetype.c
CFLAGS_l += -D__USE_FREETYPE
CFLAGS_l += $(shell $(PKC) --cflags freetype2 2> /dev/null)
LFLAGS_l += $(or $(shell $(PKC) --libs freetype2 2> /dev/null),-lfreetype)
endif

ifeq ($(disto),x11)
LFLAGS_l += -lX11
endif

ifeq ($(disto),sdl)
CFLAGS_l += $(shell $(PKC) --cflags sdl2 2> /dev/null || sdl2-config --cflags)
LFLAGS_l += $(shell $(PKC) --libs sdl2 2> /dev/null || sdl2-config --libs)
endif


$(eval $(call comp_source,l,CFLAGS_l))
LFLAGS_so += $(LFLAGS_l)
ifeq ($(target_os),darwin)
LFLAGS_so += -Wl,-install_name,@rpath/libgfx.dylib
endif
$(eval $(call link_shared,gfx,SRCS_l,LFLAGS_so,l))

# On macOS, the linker looks for `libgfx.dylib`
ifeq ($(target_os),darwin)
all: $(libdir)/libgfx.dylib
install: $(prefix)/lib/libgfx.dylib

%/libgfx.dylib: %/libgfx.so
	$(V) ln -sf libgfx.so $@
endif


# -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

install-headers: $(patsubst $(topdir)/%,$(prefix)/%,$(wildcard $(topdir)/include/*.h))

$(prefix)/include/%.h: $(topdir)/include/%.h
	$(S) mkdir -p $(dir $@)
	$(V) cp -vrP $< $@


# -=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
# Tests, run by `make check`: the drawing functions, with the back-end `bmp`
# which doesn't need any display, and the back-end SDL when it's the one used.

SRCS_ck += $(filter-out $(srcdir)/addons/disto-%.c,$(SRCS_l))
SRCS_ck += $(srcdir)/addons/disto-bmp.c
CFLAGS_ck += $(filter-out -D_DISTO_%,$(CFLAGS_l)) -I$(topdir)/src -D_DISTO_bmp

$(eval $(call comp_source,ck,CFLAGS_ck))

SRCS_cklgfx += $(topdir)/tests/cklgfx.c $(SRCS_ck)
$(eval $(call link_bin,cklgfx,SRCS_cklgfx,LFLAGS_l,ck))
CHECKS += cklgfx

ifeq ($(disto),sdl)
CFLAGS_cks += $(CFLAGS_l) -I$(topdir)/src
$(eval $(call comp_source,cks,CFLAGS_cks))
SRCS_cksdl += $(topdir)/tests/cksdl.c $(SRCS_l)
$(eval $(call link_bin,cksdl,SRCS_cksdl,LFLAGS_l,cks))
CHECKS += cksdl
endif

check: $(patsubst %,$(CHECK_MODE)_%,$(CHECKS))

ifeq ($(NODEPS),)
-include $(call fn_deps,SRCS_l,l)
-include $(call fn_deps,SRCS_cklgfx,ck)
ifeq ($(disto),sdl)
-include $(call fn_deps,SRCS_cksdl,cks)
endif
endif
