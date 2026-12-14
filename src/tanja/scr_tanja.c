/*
 * scr_tanja.c - Microwindows screen driver for the TanjaOS framebuffer.
 *
 * TanjaOS has no /dev/fb: the boot loader hands the kernel one linear
 * framebuffer and the kernel exports it (gfx.h).  This driver is upstream's
 * fb driver with the open()/mmap()/ioctl() part replaced by those calls, so
 * the generic fb subdriver machinery (fblin32.c) does the drawing straight
 * into the real screen memory - no shadow buffer, no copy on update.
 *
 * Only 32bpp 0xAARRGGBB is supported: that is what `make` asks GRUB for by
 * default (1024x768x32) and what gfx_pixel() produces, so no conversion is
 * needed anywhere.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "device.h"
#include "genfont.h"
#include "genmem.h"
#include "fb.h"
#include "tanja.h"

static PSD  TAN_Open(PSD psd);
static void TAN_Close(PSD psd);
static void TAN_SetPalette(PSD psd, int first, int count, MWPALENTRY *palette);

SCREENDEVICE	scrdev = {
	0, 0, 0, 0, 0, 0, 0, NULL, 0, NULL, 0, 0, 0, 0, 0, 0,
	gen_fonts,
	TAN_Open,
	TAN_Close,
	TAN_SetPalette,
	gen_getscreeninfo,
	gen_allocatememgc,
	gen_mapmemgc,
	gen_freememgc,
	gen_setportrait,
	NULL,				/* Update*/
	NULL				/* PreSelect*/
};

/* open the screen: build a PSD over the kernel's framebuffer*/
static PSD
TAN_Open(PSD psd)
{
	PSUBDRIVER subdriver;
	unsigned int bpp;

	if (!gfx_available()) {
		print("nanox: no framebuffer. Boot TanjaOS in a graphics mode "
		      "(the default kernel asks GRUB for 1024x768x32).\n");
		return NULL;
	}

	bpp = gfx_bpp();
	if (bpp != 32) {
		print("nanox: the framebuffer is ");
		print_dec((int)bpp);
		print("bpp, Nano-X needs 32bpp (build with GFX=1024x768x32).\n");
		return NULL;
	}

	psd->portrait = MWPORTRAIT_NONE;
	psd->xres = psd->xvirtres = (MWCOORD)gfx_width();
	psd->yres = psd->yvirtres = (MWCOORD)gfx_height();
	psd->planes = 1;
	psd->bpp = 32;
	psd->ncolors = 1 << 24;
	psd->pitch = gfx_pitch();
	psd->size = (unsigned int)(psd->yres * psd->pitch);
	psd->flags = PSF_SCREEN;
	psd->pixtype = MWPF_TRUECOLORARGB;	/* 0xAARRGGBB, as gfx_pixel() */
	psd->data_format = set_data_format(psd);

	/* pick the 32bpp linear framebuffer subdriver*/
	subdriver = select_fb_subdriver(psd);
	if (!subdriver) {
		print("nanox: no fb subdriver for 32bpp\n");
		return NULL;
	}
	set_subdriver(psd, subdriver);

	/* draw straight into the screen memory the kernel was given*/
	psd->addr = (unsigned char *)gfx_framebuffer();
	if (!psd->addr) {
		print("nanox: the kernel framebuffer pointer is null\n");
		return NULL;
	}
	return psd;
}

/* close the screen.  The kernel repaints its console when the program
 * returns, so there is nothing to restore here.*/
static void
TAN_Close(PSD psd)
{
	(void)psd;
}

/* truecolor: the engine never asks for a palette change (GdSetPalette
 * returns early for non-palette devices), so this only exists to fill the
 * driver entry point.*/
static void
TAN_SetPalette(PSD psd, int first, int count, MWPALENTRY *palette)
{
	(void)psd; (void)first; (void)count; (void)palette;
}
