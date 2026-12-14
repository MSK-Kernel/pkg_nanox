/*
 * kbd_tanja.c - Microwindows keyboard driver over the TanjaOS PS/2 keyboard.
 *
 * The kernel does not run an IRQ handler for the keyboard (IRQ1 is masked),
 * so tanja_input_poll() collects set-1 scancodes into the ring below.  This
 * driver turns them into MWKEY presses and releases with modifier state -
 * the same job upstream's kbd_ttyscan.c does, minus the Linux console
 * keymap ioctls: the table in drivers/keymap_standard.h is enough for a US
 * layout, and the shifted characters come from shiftmap[] here.
 */
#include <stdio.h>
#include <string.h>
#include "device.h"
#include "tanja.h"
#include "tanja_os.h"

static int  TAN_Open(KBDDEVICE *pkd);
static void TAN_Close(void);
static void TAN_GetModifierInfo(MWKEYMOD *modifiers, MWKEYMOD *curmodifiers);
static int  TAN_Read(MWKEY *kbuf, MWKEYMOD *modifiers, MWSCANCODE *scancode);
static int  TAN_Poll(void);

KBDDEVICE kbddev = {
	TAN_Open,
	TAN_Close,
	TAN_GetModifierInfo,
	TAN_Read,
	TAN_Poll
};

/* the unshifted table, straight from upstream */
#include "keymap_standard.h"

/* shifted characters (US layout); 0 = no shift variant */
static const char shiftmap[128] = {
	0, 0, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+',
	0, 0, 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}',
	0, 0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
	0, '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?',
	0, '*', 0, ' '
};

#define KQ_SIZE 64
static uint16_t kq[KQ_SIZE];
static int kq_head, kq_tail;
static int pending_e0;			/* an 0xE0 prefix is waiting for its byte */

static MWKEYMOD key_modstate;

/* Ctrl+Q / Ctrl+Esc: the desktop watches this directly, because the window
 * manager owns keyboard focus and does not always pass key events on */
static int quit_request;

void
tanja_kbd_reset(void)
{
	kq_head = kq_tail = 0;
	pending_e0 = 0;
	key_modstate = 0;
	quit_request = 0;
}

int
tanja_kbd_quit(void)
{
	int r = quit_request;
	quit_request = 0;
	return r;
}

/* called from the input pump with one raw byte from port 0x60 */
void
tanja_kbd_push(uint8_t byte)
{
	int next;

	if (pending_e0) {
		pending_e0 = 0;
		byte |= 0x100;		/* mark as extended: bit 8 */
	} else if (byte == 0xE0) {
		pending_e0 = 1;
		return;
	}
	next = (kq_head + 1) % KQ_SIZE;
	if (next == kq_tail)
		return;			/* queue full: drop, the shell is wedged */
	kq[kq_head] = byte;
	kq_head = next;
}

static int
TAN_Open(KBDDEVICE *pkd)
{
	(void)pkd;
	tanja_kbd_reset();
	return DRIVER_OKNOTFILEDESC;
}

static void
TAN_Close(void)
{
	tanja_kbd_reset();
}

static void
TAN_GetModifierInfo(MWKEYMOD *modifiers, MWKEYMOD *curmodifiers)
{
	if (modifiers)
		*modifiers = MWKMOD_SHIFT | MWKMOD_CTRL | MWKMOD_ALT |
			     MWKMOD_NUM | MWKMOD_CAPS | MWKMOD_LMETA | MWKMOD_RMETA;
	if (curmodifiers)
		*curmodifiers = key_modstate;
}

static int
TAN_Poll(void)
{
	tanja_input_poll();
	return kq_head != kq_tail;
}

/* update the modifier bits; returns TRUE if the key was consumed as a
 * modifier (and so must not be delivered as a character) */
static MWBOOL
UpdateKeyState(int pressed, MWKEY mwkey)
{
	if (pressed) {
		switch (mwkey) {
		case MWKEY_LCTRL:  key_modstate |= MWKMOD_LCTRL;  return TRUE;
		case MWKEY_RCTRL:  key_modstate |= MWKMOD_RCTRL;  return TRUE;
		case MWKEY_LSHIFT: key_modstate |= MWKMOD_LSHIFT; return TRUE;
		case MWKEY_RSHIFT: key_modstate |= MWKMOD_RSHIFT; return TRUE;
		case MWKEY_LALT:   key_modstate |= MWKMOD_LALT;   return TRUE;
		case MWKEY_RALT:   key_modstate |= MWKMOD_RALT;   return TRUE;
		case MWKEY_LMETA:  key_modstate |= MWKMOD_LMETA;  return TRUE;
		case MWKEY_RMETA:  key_modstate |= MWKMOD_RMETA;  return TRUE;
		case MWKEY_CAPSLOCK:
		case MWKEY_NUMLOCK:
			return TRUE;		/* toggled on release */
		default:
			return FALSE;
		}
	}

	switch (mwkey) {
	case MWKEY_LCTRL:  key_modstate &= ~MWKMOD_LCTRL;  return TRUE;
	case MWKEY_RCTRL:  key_modstate &= ~MWKMOD_RCTRL;  return TRUE;
	case MWKEY_LSHIFT: key_modstate &= ~MWKMOD_LSHIFT; return TRUE;
	case MWKEY_RSHIFT: key_modstate &= ~MWKMOD_RSHIFT; return TRUE;
	case MWKEY_LALT:   key_modstate &= ~MWKMOD_LALT;   return TRUE;
	case MWKEY_RALT:   key_modstate &= ~MWKMOD_RALT;   return TRUE;
	case MWKEY_LMETA:  key_modstate &= ~MWKMOD_LMETA;  return TRUE;
	case MWKEY_RMETA:  key_modstate &= ~MWKMOD_RMETA;  return TRUE;
	case MWKEY_CAPSLOCK: key_modstate ^= MWKMOD_CAPS;  return TRUE;
	case MWKEY_NUMLOCK:  key_modstate ^= MWKMOD_NUM;   return TRUE;
	default:
		return FALSE;
	}
}

static MWKEY
TranslateScancode(int scancode, MWKEYMOD modstate)
{
	MWKEY	mwkey = keymap[scancode];
	int	shift = (modstate & MWKMOD_SHIFT) != 0;
	int	caps = (modstate & MWKMOD_CAPS) != 0;

	if (mwkey >= 'a' && mwkey <= 'z') {
		/* caps only flips letters, and cancels shift like on a real
		 * console keyboard */
		if (shift ^ caps)
			mwkey = (MWKEY)(mwkey - 'a' + 'A');
		return mwkey;
	}
	if (shift && shiftmap[scancode])
		return (MWKEY)shiftmap[scancode];

	/* num lock turns the keypad into digits */
	if ((modstate & MWKMOD_NUM) && mwkey >= MWKEY_KP0 && mwkey <= MWKEY_KP9)
		return (MWKEY)(mwkey - MWKEY_KP0 + '0');
	if ((modstate & MWKMOD_NUM) && mwkey == MWKEY_KP_PERIOD)
		return '.';
	return mwkey;
}

static int
TAN_Read(MWKEY *kbuf, MWKEYMOD *modifiers, MWSCANCODE *scancode)
{
	uint16_t code;
	uint8_t raw;
	int sc, pressed;
	MWKEY mwkey;

	tanja_input_poll();
	if (kq_head == kq_tail)
		return KBD_NODATA;

	code = kq[kq_tail];
	kq_tail = (kq_tail + 1) % KQ_SIZE;

	raw = (uint8_t)(code & 0xFF);
	pressed = (raw & 0x80) == 0;
	sc = raw & 0x7F;
	if (sc >= 128)
		return KBD_NODATA;

	mwkey = TranslateScancode(sc, key_modstate);
	if (mwkey == MWKEY_UNKNOWN)
		return KBD_NODATA;

	if (UpdateKeyState(pressed, mwkey)) {
		/* a modifier or lock: state changed, nothing to deliver */
		return KBD_NODATA;
	}

	if (pressed && (key_modstate & (MWKMOD_LCTRL | MWKMOD_RCTRL)) &&
	    (mwkey == 'q' || mwkey == 'Q' || mwkey == MWKEY_ESCAPE))
		quit_request = 1;

	*kbuf = mwkey;
	*modifiers = key_modstate;
	*scancode = (MWSCANCODE)sc;
	return pressed ? KBD_KEYPRESS : KBD_KEYRELEASE;
}
