/*
 * mwconfig_tanja.h - Microwindows / Nano-X configuration for TanjaOS.
 *
 * Included at the top of include/mwconfig.h (via -DMWCONFIG_FILE) so every
 * #ifndef in that header takes our value.  The build passes this file with
 * -I ports/nanox/tanja.
 *
 * TanjaOS shape:
 *   - one linear 32bpp framebuffer handed over by the boot loader, no /dev/fb
 *   - PS/2 keyboard and mouse polled through the kernel (no file descriptors)
 *   - the whole Nano-X server is linked into the application (NONETWORK), so a
 *     single ET_REL package is a complete desktop
 */

/* platform identification, used by the #if TANJA blocks added to the port */
#define TANJA			1
#define UNIX			1		/* POSIX-shaped sources, no POSIX syscalls */

/* server linked into the application, built-in window manager */
#define NONETWORK		1
#define NANOWM			1
#define THREADSAFE		0

/* no file-descriptor event loop: srvmain.c's generic polling GsSelect is used */
#define HAVE_SELECT		0
#define HAVE_SIGNAL		0
#define HAVE_MMAP		0
#define HAVE_SHAREDMEM_SUPPORT	0
#define VTSWITCH		0
#define HAVE_TEXTMODE		0

/* keep the bits a desktop needs, drop the heavy/optional ones */
#define DEBUG			0
#define HAVE_FLOAT		1
#define USE_ALLOCA		0
#define MW_FEATURE_SHAPES	1		/* arcs, ellipses, polygons, stipple */
#define MW_FEATURE_AREAS	1		/* GrArea / GrReadArea */
#define MW_FEATURE_TIMERS	1		/* MWTIMER */
#define MW_FEATURE_BITMAPS	1
#define MW_FEATURE_IMAGES	1
#define MW_FEATURE_CLIENTDATA	1
#define MW_FEATURE_INTL		0		/* no DBCS / CJK font machinery */
#define MW_FEATURE_PORTRAIT	0		/* the screen is always upright */
#define MW_FEATURE_PALETTE	0		/* 32bpp truecolor only */
#define MW_FEATURE_TINY		0

/* the palette tables in devpal*.c are not linked in */
#define NOSTDPAL1
#define NOSTDPAL2
#define NOSTDPAL4
#define NOSTDPAL8

/* fonts and images come from the TanjaOS filesystem when a program asks for
 * a font by name; the built-in system fonts are compiled in */
#define HAVE_FILEIO		1
#define HAVE_BMP_SUPPORT	1
#define HAVE_GIF_SUPPORT	1
#define HAVE_PNM_SUPPORT	1
#define HAVE_XPM_SUPPORT	1
#define HAVE_FNT_SUPPORT	1
#define HAVE_PCF_SUPPORT	1
#define MW_FONT_DIR		"/usr/share/fonts/mw"
#define FNT_FONT_DIR		"/usr/share/fonts/mw"
#define PCF_FONT_DIR		"/usr/share/fonts/mw"

/* 32bpp 0xAARRGGBB, exactly what gfx_pixel() writes */
#define SCREEN_WIDTH		1024
#define SCREEN_HEIGHT		768
#define SCREEN_DEPTH		32
#define MWPIXEL_FORMAT		MWPF_TRUECOLORARGB
