/*
 * tanja_os.c - operating system glue for Nano-X on TanjaOS.
 *
 *  input   : one poll of the i8042 that feeds both the mouse and the keyboard
 *  time    : kernel millisecond tick
 *  shims   : the handful of POSIX calls Microwindows still makes
 *
 * Everything here is a thin wrapper over an exported kernel symbol, so a
 * Nano-X package never needs a syscall layer of its own.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "device.h"
#include "tanja.h"
#include "tanja_os.h"

/* input pump */

void tanja_input_poll(void)
{
	/* Drain everything the controller holds.  Status bit 0x20 says the byte
	 * came from the auxiliary (mouse) device; the kernel's mouse_feed()
	 * assembles packets and keeps the absolute position. */
	for (;;) {
		uint8_t st = inb(0x64);
		uint8_t b;

		if (!(st & 1))
			break;
		b = inb(0x60);
		if (st & 0x20)
			tanja_mouse_byte(b);
		else {
			tanja_hotkey_feed(b);	/* Ctrl+Alt+F3 leaves the desktop for the login */
			tanja_kbd_push(b);
		}
	}
}

/* screen ownership */

/* While a program owns the screen the kernel console must not draw: the
 * cursor blink in particular would keep stamping a caret on our desktop. */
void tanja_screen_takeover(void)
{
	gfx_console_enable(0);
	kb_raw_mode = 1;		/* no Ctrl+C sniffing: the bytes are ours */
}

void tanja_screen_release(void)
{
	kb_raw_mode = 0;
	gfx_console_enable(1);
}

/* time */

/* Microwindows calls GdGetTickCount/GdDelay in drivers/osdep.c; those are
 * patched to call the two below. */
MWTIMEOUT tanja_ticks_ms(void)
{
	return (MWTIMEOUT)get_uptime_ms();
}

void tanja_sleep_ms(MWTIMEOUT msecs)
{
	timer_delay_ms((uint32_t)msecs);
}

/* POSIX shims */

/* Nano-X only uses usleep() for a couple of small waits (autorepeat and the
 * "give the server a moment" paths); the kernel tick is 10ms, which is the
 * right granularity here anyway. */
int usleep(unsigned int usec)
{
	uint32_t ms = usec / 1000;
	if (ms == 0 && usec)
		ms = 1;
	timer_delay_ms(ms);
	return 0;
}

unsigned int sleep(unsigned int seconds)
{
	uint32_t start = get_uptime_ms();
	while (get_uptime_ms() - start < seconds * 1000u)
		timer_delay_ms(10);
	return 0;
}

int getpid(void)
{
	return 1;			/* there is exactly one process */
}

/* No processes to signal: pretend the signal was delivered.  Nano-X uses
 * this for nothing that matters on a single-process system. */
int kill(int pid, int sig)
{
	(void)pid; (void)sig;
	return 0;
}

/* mmap is not available; every caller in the linked-server build is a
 * shared-memory path that HAVE_SHAREDMEM_SUPPORT=0 already disables, so
 * these exist only to satisfy a stray reference. */
void *mmap(void *addr, size_t len, int prot, int flags, int fd, long off)
{
	(void)addr; (void)len; (void)prot; (void)flags; (void)fd; (void)off;
	return (void *)-1;
}

int munmap(void *addr, size_t len)
{
	(void)addr; (void)len;
	return 0;
}

int getpagesize(void)
{
	return 4096;
}

/* TanjaOS has no permission check for a plain open: a path either exists or
 * it does not.  Microwindows uses access() only to decide whether a font
 * file is worth opening. */
int access(const char* path, int mode)
{
	(void)mode;
	return fs_file_exists(path) ? 0 : -1;
}
