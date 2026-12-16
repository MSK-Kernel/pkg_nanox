/*
 * tanja_os.h - the TanjaOS side of the Nano-X port.
 *
 * TanjaOS has no file descriptors for input: the kernel polls the PS/2
 * controller itself.  A single pump drains it and hands each byte to the
 * right place - mouse bytes to the kernel's mouse driver (mouse_feed), key
 * bytes to this port's scancode queue.  Both device Poll() hooks call it, so
 * it does not matter which one the server asks first.
 */
#ifndef TANJA_OS_H
#define TANJA_OS_H

#include <stdint.h>

/* drain the i8042 output buffer: mouse bytes to tanja_mouse_byte(),
 * keyboard bytes to the scancode queue */
void tanja_input_poll(void);

/* mouse packet assembler (mou_tanja.c) */
void tanja_mouse_byte(uint8_t byte);

/* keyboard scancode queue (kbd_tanja.c) */
void tanja_kbd_push(uint8_t byte);	/* raw byte as it came from the port */
void tanja_kbd_reset(void);

/* kernel: tracks Ctrl+Alt+F3 (login) in every scancode; may not return */
void tanja_hotkey_feed(uint8_t sc);

/* turn the kernel console off/on around the desktop */
void tanja_screen_takeover(void);
void tanja_screen_release(void);

#endif /* TANJA_OS_H */
