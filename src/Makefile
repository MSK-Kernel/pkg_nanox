# ports/nanox/Makefile - build Nano-X (Microwindows 0.96pre) as a TanjaOS ELF32 program.
#
# Nano-X is a separately installable package, never a kernel built-in: this
# builds ONE ET_REL object that is uploaded as the file "nanox" in
# MSK-Kernel/pkg_nanox, and `sudo pkg install nanox` puts it at
# /usr/bin/nanox.o, so the shell command is plain `nanox`.
#
# The server, the built-in window manager and the Nano-X client library are
# all linked into that single object (NONETWORK / LINK_APP_INTO_SERVER), so
# there is no socket and no second binary.
#
# Outputs (in build/):
#   nanox.elf  the merged relocatable program (engine + drivers + server + app)
#   nanox      the package payload: same object, ready to upload

CC         ?= gcc
LD         ?= ld
ARCH_FLAGS ?= -m32
OBJCOPY    ?= objcopy

GCC_INC := $(shell $(CC) $(ARCH_FLAGS) -print-file-name=include)

# Where the headers come from (override on the command line when building
# outside the old kernel-tree layout):
#   KINC    the kernel's own headers: tanja.h, gfx.h, mouse.h ...
#           = <TanjaOS tree>/include
#   STDINC  the standard C headers TanjaOS ships in /usr/include
#           = <pkg_tcc>/src/std-include
#   example: make KINC=../tanjaos/include STDINC=../pkg_tcc/src/std-include
KINC   ?= ../../include
STDINC ?= ../../tools/tcc/std-include

INCS = -I mw/include -I mw/drivers -I tanja -I $(KINC) \
       -isystem $(STDINC) -isystem $(GCC_INC)

CFLAGS = $(ARCH_FLAGS) -Os -ffreestanding -nostdinc $(INCS) \
         -fno-stack-protector -fno-builtin -fno-pic -fno-pie -fno-common \
         -fno-asynchronous-unwind-tables -w \
         -DMWCONFIG_FILE='"mwconfig_tanja.h"' \
         -include tanja_compat.h

# engine: the device-independent drawing core.  Fonts and images we do not
# support (freetype, t1lib, harfbuzz, png/jpeg/tiff) are not vendored at all.
ENGINE_SRC = \
	convblit_8888 convblit_frameb convblit_mask \
	devarc devblit devclip devdraw devfont devimage devimage_stretch \
	devkbd devlist devmouse devopen devpoly devrgn devrgn2 devstipple \
	devtimer font_fnt font_pcf image_bmp image_gif image_pnm image_xpm selfont

# drivers: the generic framebuffer plumbing (fb.c/fblin32.c) plus the three
# TanjaOS drivers, which replace scr_fb/mou_*/kbd_* from upstream.
DRIVER_SRC = fb fblin1 fblin2 fblin4 fblin8 fblin16 fblin24 fblin32 genfont genmem rasterops osdep

# TanjaOS platform drivers and OS glue (not part of the Microwindows tree)
TANJA_SRC = scr_tanja mou_tanja kbd_tanja tanja_os

# the Nano-X server, window manager and client library (linked server mode)
NANOX_SRC = srvmain srvfunc srvutil srvevent srvclip srvnonet \
            nxdraw nxpaintnc nxutil nxtransform \
            wmaction wmclients wmevents wmutil

# built-in fonts (genfont.c refers to these by symbol)
FONT_SRC = X6x13 winFreeSansSerif11x13

APP_SRC = nanox_main

OBJS = \
	$(ENGINE_SRC:%=build/engine/%.o) \
	$(DRIVER_SRC:%=build/drivers/%.o) \
	$(TANJA_SRC:%=build/tanja/%.o) \
	$(NANOX_SRC:%=build/srv/%.o) \
	$(FONT_SRC:%=build/fonts/%.o) \
	$(APP_SRC:%=build/app/%.o)

all: build/nanox

build/nanox.elf: $(OBJS)
	@echo "[LD] nanox.elf ($(words $(OBJS)) objects)"
	$(LD) -r -m elf_i386 $(OBJS) -o $@

# the package payload: one relocatable object, uploaded to pkg_nanox as "nanox"
build/nanox: build/nanox.elf
	cp $< $@

build/engine/%.o: mw/engine/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/drivers/%.o: mw/drivers/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/tanja/%.o: tanja/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/srv/%.o: mw/nanox/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/fonts/%.o: mw/fonts/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/app/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf build

.PHONY: all clean
