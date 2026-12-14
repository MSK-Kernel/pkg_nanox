/*
 * mou_tanja.c - Microwindows mouse driver over the TanjaOS PS/2 mouse.
 *
 * The kernel can drive the PS/2 mouse itself (mouse.h), but it does not hand
 * a program the raw stream, and a Nano-X package must work on a stock kernel
 * without new exports.  So this driver owns the mouse: it asks the kernel to
 * start the device (mouse_enable), then assembles the 3-byte packets from the
 * bytes the input pump passes in and keeps its own absolute position and
 * button state.
 *
 * Packet layout (standard PS/2 mouse, 3-byte mode):
 *   byte0  bit3 = 1 always (packet header), bit2/1/0 = middle/right/left,
 *          bit4/5 = sign of dx/dy, bit6/7 = overflow
 *   byte1  dx, byte2 dy (positive is up)
 */
#include <stdio.h>
#include "device.h"
#include "tanja.h"
#include "tanja_os.h"

static int  TAN_Open(MOUSEDEVICE *pmd);
static void TAN_Close(void);
static int  TAN_GetButtonInfo(void);
static void TAN_GetDefaultAccel(int *pscale, int *pthresh);
static int  TAN_Read(MWCOORD *dx, MWCOORD *dy, MWCOORD *dz, int *bp);
static int  TAN_Poll(void);

MOUSEDEVICE mousedev = {
	TAN_Open,
	TAN_Close,
	TAN_GetButtonInfo,
	TAN_GetDefaultAccel,
	TAN_Read,
	TAN_Poll,
	MOUSE_NORMAL
};

static int	pos_x, pos_y;		/* absolute, in screen pixels */
static int	buttons;		/* MOUSE_LEFT / RIGHT / MIDDLE */
static int	changed;		/* something moved since the last read */

static uint8_t	pkt[3];
static int	pkt_n;

static void
clamp_position(void)
{
	int w = (int)gfx_width();
	int h = (int)gfx_height();

	if (pos_x < 0) pos_x = 0;
	if (pos_y < 0) pos_y = 0;
	if (pos_x > w - 1) pos_x = w - 1;
	if (pos_y > h - 1) pos_y = h - 1;
}

/* called from the input pump for every byte that came from the aux port */
void
tanja_mouse_byte(uint8_t byte)
{
	int dx, dy, nb;

	if (pkt_n == 0 && !(byte & 0x08))
		return;			/* out of step: wait for a packet header */
	pkt[pkt_n++] = byte;
	if (pkt_n < 3)
		return;
	pkt_n = 0;
	if (pkt[0] & 0xC0)
		return;			/* overflow: drop the packet */

	dx = (int)pkt[1] - ((pkt[0] & 0x10) ? 256 : 0);
	dy = (int)pkt[2] - ((pkt[0] & 0x20) ? 256 : 0);
	nb = pkt[0] & 0x07;

	pos_x += dx;
	pos_y -= dy;			/* the mouse reports "up" as positive */
	clamp_position();
	if (nb != buttons) {
		buttons = nb;
		changed = 1;
	}
	if (dx || dy)
		changed = 1;
}

static int
TAN_Open(MOUSEDEVICE *pmd)
{
	(void)pmd;
	if (!mouse_enable(1))
		return DRIVER_OKNULLDEV;	/* no mouse: the cursor stays hidden */

	pkt_n = 0;
	buttons = 0;
	changed = 1;
	/* start in the middle of the screen rather than in the corner */
	pos_x = (int)gfx_width() / 2;
	pos_y = (int)gfx_height() / 2;
	return DRIVER_OKNOTFILEDESC;
}

static void
TAN_Close(void)
{
	mouse_enable(0);
}

static int
TAN_GetButtonInfo(void)
{
	return MWBUTTON_L | MWBUTTON_R | MWBUTTON_M;
}

static void
TAN_GetDefaultAccel(int *pscale, int *pthresh)
{
	/* only used for relative mice */
	*pscale = 1;
	*pthresh = 1;
}

/* 1 when the mouse state changed since the last call */
static int
TAN_Poll(void)
{
	tanja_input_poll();
	return changed;
}

static int
TAN_Read(MWCOORD *dx, MWCOORD *dy, MWCOORD *dz, int *bp)
{
	tanja_input_poll();
	if (!changed)
		return MOUSE_NODATA;
	changed = 0;

	*dx = (MWCOORD)pos_x;
	*dy = (MWCOORD)pos_y;
	*dz = 0;
	*bp = 0;
	if (buttons & MOUSE_LEFT)   *bp |= MWBUTTON_L;
	if (buttons & MOUSE_RIGHT)  *bp |= MWBUTTON_R;
	if (buttons & MOUSE_MIDDLE) *bp |= MWBUTTON_M;
	return MOUSE_ABSPOS;
}
