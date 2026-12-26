/*
 * nanox_main.c - the Nano-X desktop for TanjaOS.
 *
 * This is the payload of the `nanox` package: the Nano-X server, its built-in
 * window manager (nanowm) and the client library are linked into it, and this
 * file is the client.  `nanox` in the shell runs main(), which puts the
 * desktop on the kernel framebuffer and returns when you choose Quit in the
 * Applications menu.  Ctrl+Alt+F3 is handled by the kernel, not by this program:
 * it leaves the desktop from anywhere for a fresh login and shell.
 *
 * One client owns every window (a linked-server Nano-X program runs the server
 * in the same thread, driven by GrGetNextEvent), so the whole desktop is drawn
 * by the code below:
 *
 *   wallpaper     gradient with a big clock
 *   taskbar       Applications button, one button per open window, clock
 *   Applications menu  Terminal, DOOM (only when it is installed), System Info, Quit
 *   Terminal      runs shell commands through the kernel's execute_command();
 *                 output is captured with the kernel's tanja_out_hook.  Typing
 *                 `doom` there (or choosing DOOM in the menu) hands the whole
 *                 screen to DOOM and brings the desktop back when it quits.
 *   System Info   screen mode, user, host, uptime
 *
 * entry/exit: the kernel calls main(char* args) on the kernel stack, so the
 * desktop runs on a private stack, like the Doom port does.  Returning from
 * main() (or the exit() inside GrClose) gets back to the shell: the kernel
 * restores its console, mouse state and keyboard mode on every way out.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nano-X.h"
#include "tanja.h"
#include "tanja_os.h"

/* kernel services that are not in tanja.h */
extern void (*tanja_out_hook)(char c);
extern void (*tanja_idle_hook)(void);	/* called while the network code waits */
extern int  exec_get_depth(void);
extern const char* acc_cur_home(void);
extern int  fs_file_exists(const char* path);
extern void fs_get_current_path(char* path);
extern int  mouse_enable(int on);
extern void gfx_console_enable(int on);
extern void GsRedrawScreen(void);	/* the server is linked into this program */

/* geometry */

#define BAR_H		44
#define PAD		12
#define START_X		8
#define START_W		128
#define BTN_X0		148
#define BTN_W		132
#define BTN_GAP		8

#define MENU_W		264
#define MENU_ITEM_H	44
#define MENU_HEAD_H	64
#define MENU_PAD	6

#define SYS_W		340		/* System Info window size */
#define SYS_H		160

#define TCOLS		96
#define TROWS		30
#define TLINES		400		/* scrollback ring */
#define TPAD		8
#define TIN_MAX		200
#define THIST		16

static GR_WINDOW_ID	w_desk, w_bar, w_menu, w_term, w_sys;
static GR_GC_ID		gc;
static GR_FONT_ID	f_ui, f_mono;
static GR_TIMER_ID	timer_tick;
static int		scr_w, scr_h;
static int		running = 1;

/* term_shown / sys_shown: the window is open, so it has a taskbar button.
 * term_min / sys_min: it is minimized (hidden, the button stays). */
static int		term_shown, sys_shown, term_min, sys_min, menu_open;
static int		menu_hover = -1;
static int		term_cw, term_ch;	/* terminal cell size */
static int		term_w, term_h;		/* terminal client size */
static int		last_sec = -1;

/* palette */

#define C_TOP		GR_RGB(0x14, 0x1c, 0x36)
#define C_BAR		GR_RGB(0x10, 0x16, 0x26)
#define C_BAR_LINE	GR_RGB(0x2a, 0x36, 0x56)
#define C_ACCENT	GR_RGB(0x5a, 0xa9, 0xff)
#define C_ACCENT_DK	GR_RGB(0x2f, 0x6f, 0xc4)
#define C_TEXT		GR_RGB(0xea, 0xf0, 0xfa)
#define C_DIM		GR_RGB(0x8f, 0x9e, 0xbb)
#define C_CARD		GR_RGB(0x0d, 0x12, 0x20)
#define C_CARD_EDGE	GR_RGB(0x27, 0x33, 0x4d)
#define C_HOVER		GR_RGB(0x24, 0x34, 0x58)
#define C_BTN		GR_RGB(0x1b, 0x25, 0x3d)
#define C_TERM_BG	GR_RGB(0x0b, 0x0f, 0x19)
#define C_TERM_FG	GR_RGB(0xd7, 0xe1, 0xf2)
#define C_TERM_CUR	GR_RGB(0x5a, 0xa9, 0xff)

/* drawing helpers */

static void
fill(GR_DRAW_ID id, int x, int y, int w, int h, GR_COLOR c)
{
	if (w <= 0 || h <= 0)
		return;
	GrSetGCForeground(gc, c);
	GrFillRect(id, gc, x, y, w, h);
}

static void
frame(GR_DRAW_ID id, int x, int y, int w, int h, GR_COLOR c)
{
	GrSetGCForeground(gc, c);
	GrRect(id, gc, x, y, w, h);
}

static void
text(GR_DRAW_ID id, GR_FONT_ID font, int x, int y, const char* s, GR_COLOR c)
{
	int n = (int)strlen(s);

	if (n == 0)
		return;
	GrSetGCFont(gc, font);
	GrSetGCForeground(gc, c);
	GrText(id, gc, x, y, (void*)s, n, GR_TFASCII | GR_TFTOP);
}

static int
text_w(GR_FONT_ID font, const char* s)
{
	GR_SIZE w, h, base;

	GrSetGCFont(gc, font);
	GrGetGCTextSize(gc, (void*)s, (int)strlen(s), GR_TFASCII | GR_TFTOP, &w, &h, &base);
	return (int)w;
}

static void
text_right(GR_DRAW_ID id, GR_FONT_ID font, int right, int y, const char* s, GR_COLOR c)
{
	text(id, font, right - text_w(font, s), y, s, c);
}

static int
nx_streq(const char* a, const char* b)
{
	while (*a && *a == *b) { a++; b++; }
	return *a == *b;
}

static void
num2(char* p, int v)
{
	p[0] = (char)('0' + (v / 10) % 10);
	p[1] = (char)('0' + v % 10);
}

/* real time clock (CMOS) */

struct now { int h, m, s, d, mo, y, valid; };

static unsigned char
cmos(unsigned char reg)
{
	outb(0x70, reg);
	return inb(0x71);
}

static void
rtc_now(struct now* n)
{
	int tries, sec = 0, min = 0, hour = 0, day = 0, mon = 0, year = 0, b;

	for (tries = 0; tries < 5; tries++) {
		int spin = 0;
		while ((cmos(0x0A) & 0x80) && spin++ < 100000)
			;
		sec = cmos(0); min = cmos(2); hour = cmos(4);
		day = cmos(7); mon = cmos(8); year = cmos(9);
		if (!(cmos(0x0A) & 0x80))
			break;
	}
	b = cmos(0x0B);
	if (!(b & 4)) {						/* BCD */
		sec = (sec & 15) + (sec >> 4) * 10;
		min = (min & 15) + (min >> 4) * 10;
		hour = ((hour & 0x0F) + ((hour & 0x70) >> 4) * 10) | (hour & 0x80);
		day = (day & 15) + (day >> 4) * 10;
		mon = (mon & 15) + (mon >> 4) * 10;
		year = (year & 15) + (year >> 4) * 10;
	}
	if (!(b & 2) && (hour & 0x80))
		hour = ((hour & 0x7F) + 12) % 24;
	n->h = hour; n->m = min; n->s = sec; n->d = day; n->mo = mon; n->y = 2000 + year;
	n->valid = !(mon < 1 || mon > 12 || day < 1 || day > 31 || hour > 23 || min > 59 || sec > 59);
	if (!n->valid) {					/* no usable RTC: show uptime */
		uint32_t up = get_uptime_ms() / 1000;
		n->h = (int)((up / 3600) % 24); n->m = (int)((up / 60) % 60); n->s = (int)(up % 60);
	}
}

/* application discovery */

static int
doom_installed(void)
{
	return fs_file_exists("/usr/bin/doom.o") || fs_file_exists("/bin/doom.o") ||
	       fs_file_exists("/Programs/doom.o") || fs_file_exists("/Programs/doom");
}

/* wallpaper */

#define WALL_BAND	4

static GR_COLOR
wall_color(int y)
{
	int den = scr_h > 1 ? scr_h - 1 : 1;
	int r = 0x14 + (0x05 - 0x14) * y / den;
	int g = 0x1c + (0x08 - 0x1c) * y / den;
	int b = 0x36 + (0x10 - 0x36) * y / den;

	return GR_RGB(r, g, b);
}

/* repaint a horizontal slice of the wallpaper (same colour for a given y, so
 * partial repaints match the full one) */
static void
wall_rect(int x, int y, int w, int h)
{
	int yy = y - (y % WALL_BAND);

	for (; yy < y + h; yy += WALL_BAND) {
		int y0 = yy < y ? y : yy;
		int y1 = yy + WALL_BAND > y + h ? y + h : yy + WALL_BAND;

		fill(w_desk, x, y0, w, y1 - y0, wall_color(yy));
	}
}

/* seven segment digits for the big desktop clock */
static const unsigned char seg7[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };

static void
draw_digit(GR_WINDOW_ID wid, int x, int y, int w, int h, int t, int digit, GR_COLOR on)
{
	unsigned char m = seg7[digit % 10];
	int mid = y + h / 2;

	if (m & 0x01) fill(wid, x + t, y, w - 2 * t, t, on);
	if (m & 0x02) fill(wid, x + w - t, y + t, t, h / 2 - t, on);
	if (m & 0x04) fill(wid, x + w - t, mid, t, h / 2 - t, on);
	if (m & 0x08) fill(wid, x + t, y + h - t, w - 2 * t, t, on);
	if (m & 0x10) fill(wid, x, mid, t, h / 2 - t, on);
	if (m & 0x20) fill(wid, x, y + t, t, h / 2 - t, on);
	if (m & 0x40) fill(wid, x + t, mid - t / 2, w - 2 * t, t, on);
}

#define CLK_X		72
#define CLK_Y		72
#define CLK_DW		44
#define CLK_DH		76
#define CLK_T		7
#define CLK_W		260
#define CLK_H		140

static void
draw_desk_clock(void)
{
	static const char* mon[] = { "January","February","March","April","May","June",
				     "July","August","September","October","November","December" };
	struct now n;
	char buf[48];
	int x = CLK_X, i;

	rtc_now(&n);
	wall_rect(CLK_X - 8, CLK_Y - 8, CLK_W, CLK_H);

	draw_digit(w_desk, x, CLK_Y, CLK_DW, CLK_DH, CLK_T, n.h / 10, C_TEXT); x += CLK_DW + 10;
	draw_digit(w_desk, x, CLK_Y, CLK_DW, CLK_DH, CLK_T, n.h % 10, C_TEXT); x += CLK_DW + 8;
	fill(w_desk, x, CLK_Y + CLK_DH / 3 - 3, 7, 7, C_ACCENT);
	fill(w_desk, x, CLK_Y + 2 * CLK_DH / 3 - 3, 7, 7, C_ACCENT);
	x += 7 + 12;
	draw_digit(w_desk, x, CLK_Y, CLK_DW, CLK_DH, CLK_T, n.m / 10, C_TEXT); x += CLK_DW + 10;
	draw_digit(w_desk, x, CLK_Y, CLK_DW, CLK_DH, CLK_T, n.m % 10, C_TEXT);

	if (n.valid) {
		i = sprintf(buf, "%s %d, %d", mon[n.mo - 1], n.d, n.y);
		(void)i;
	} else {
		sprintf(buf, "uptime");
	}
	text(w_desk, f_ui, CLK_X + 2, CLK_Y + CLK_DH + 18, buf, C_DIM);
}

static void
draw_wallpaper(void)
{
	wall_rect(0, 0, scr_w, scr_h);
	draw_desk_clock();

	text(w_desk, f_ui, CLK_X + 2, CLK_Y - 34, "TanjaOS", C_ACCENT);
}

/* taskbar */

static int
btn_x(int i)
{
	return BTN_X0 + i * (BTN_W + BTN_GAP);
}

static void
draw_task_button(int i, const char* label, int minimized, int active)
{
	int x = btn_x(i);

	fill(w_bar, x, 6, BTN_W, BAR_H - 12, active ? C_HOVER : C_BTN);
	if (!minimized)
		fill(w_bar, x + 10, BAR_H - 9, BTN_W - 20, 3, active ? C_ACCENT : C_ACCENT_DK);
	text(w_bar, f_ui, x + 14, 15, label, minimized ? C_DIM : C_TEXT);
}

static void
draw_bar(void)
{
	struct now n;
	char buf[16];
	GR_WINDOW_ID focus = GrGetFocus();
	int slot = 0;

	fill(w_bar, 0, 0, scr_w, BAR_H, C_BAR);
	fill(w_bar, 0, 0, scr_w, 1, C_BAR_LINE);

	/* the Applications button opens the menu */
	fill(w_bar, START_X, 6, START_W, BAR_H - 12, menu_open ? C_ACCENT : C_ACCENT_DK);
	text(w_bar, f_ui, START_X + (START_W - text_w(f_ui, "Applications")) / 2, 15, "Applications", C_TEXT);

	if (term_shown)
		draw_task_button(slot++, "Terminal", term_min, !term_min && focus == w_term);
	if (sys_shown)
		draw_task_button(slot++, "System Info", sys_min, !sys_min && focus == w_sys);

	rtc_now(&n);
	sprintf(buf, "%02d:%02d", n.h, n.m);
	text_right(w_bar, f_ui, scr_w - PAD - 2, 15, buf, C_TEXT);
}

/* start menu */

#define MI_TERM		0
#define MI_DOOM		1
#define MI_SYS		2
#define MI_QUIT		3

static int menu_ids[4];
static int menu_n;
static int menu_h;

static void
menu_layout(void)
{
	menu_n = 0;
	menu_ids[menu_n++] = MI_TERM;
	if (doom_installed())
		menu_ids[menu_n++] = MI_DOOM;
	menu_ids[menu_n++] = MI_SYS;
	menu_ids[menu_n++] = MI_QUIT;
	menu_h = MENU_HEAD_H + menu_n * MENU_ITEM_H + MENU_PAD * 2;
}

static const char*
menu_label(int id)
{
	switch (id) {
	case MI_TERM: return "Terminal";
	case MI_DOOM: return "DOOM";
	case MI_SYS:  return "System Info";
	default:      return "Quit";
	}
}

static void
draw_menu(void)
{
	char buf[64];
	int i;

	fill(w_menu, 0, 0, MENU_W, menu_h, C_CARD);
	frame(w_menu, 0, 0, MENU_W - 1, menu_h - 1, C_CARD_EDGE);
	fill(w_menu, 1, 1, MENU_W - 2, MENU_HEAD_H - 2, C_BAR);
	fill(w_menu, 1, MENU_HEAD_H - 2, MENU_W - 2, 1, C_BAR_LINE);
	text(w_menu, f_ui, PAD + 4, 14, "TanjaOS", C_ACCENT);
	sprintf(buf, "%s@%s", acc_cur_name() ? acc_cur_name() : "user", acc_hostname());
	text(w_menu, f_ui, PAD + 4, 34, buf, C_DIM);

	for (i = 0; i < menu_n; i++) {
		int y = MENU_HEAD_H + MENU_PAD + i * MENU_ITEM_H;
		int id = menu_ids[i];

		if (i == menu_hover)
			fill(w_menu, MENU_PAD, y, MENU_W - 2 * MENU_PAD, MENU_ITEM_H - 4, C_HOVER);
		if (id == MI_QUIT)
			fill(w_menu, MENU_PAD + 8, y - 2, MENU_W - 2 * MENU_PAD - 16, 1, C_BAR_LINE);
		/* small coloured marker per entry */
		fill(w_menu, PAD + 4, y + 13, 10, 10,
		     id == MI_DOOM ? GR_RGB(0xe0, 0x4b, 0x3c) :
		     id == MI_QUIT ? GR_RGB(0x8f, 0x9e, 0xbb) : C_ACCENT);
		text(w_menu, f_ui, PAD + 28, y + 13, menu_label(id), C_TEXT);
	}
}

static int
menu_x(void) { return START_X; }

static int
menu_y(void) { return scr_h - BAR_H - menu_h - 6; }

static void
menu_show(void)
{
	menu_layout();
	menu_hover = -1;
	GrResizeWindow(w_menu, MENU_W, menu_h);
	GrMoveWindow(w_menu, menu_x(), menu_y());
	GrMapWindow(w_menu);
	GrRaiseWindow(w_menu);
	menu_open = 1;
	draw_menu();
	draw_bar();
}

static void
menu_hide(void)
{
	if (!menu_open)
		return;
	menu_open = 0;
	GrUnmapWindow(w_menu);
	draw_bar();
}

static int
menu_item_at(int rx, int ry)
{
	int i;

	if (rx < menu_x() || rx >= menu_x() + MENU_W || ry < menu_y() || ry >= menu_y() + menu_h)
		return -2;			/* outside the menu */
	i = (ry - menu_y() - MENU_HEAD_H - MENU_PAD) / MENU_ITEM_H;
	if (ry - menu_y() < MENU_HEAD_H + MENU_PAD || i < 0 || i >= menu_n)
		return -1;			/* header or padding */
	return i;
}

/* terminal */

static char	tbuf[TLINES][TCOLS];
static int	tcur;			/* ring index of the line being written */
static int	tcol;
static int	tscroll;		/* lines scrolled back from the bottom */
static int	tnlines;		/* lines in use, up to TLINES */
static char	tin[TIN_MAX];
static int	tin_len;
static char	thist[THIST][TIN_MAX];
static int	thist_n, thist_pos;
static int	tbusy;

static void
tline_clear(int ring)
{
	memset(tbuf[ring], ' ', TCOLS);
}

static void
tnewline(void)
{
	tcur = (tcur + 1) % TLINES;
	tline_clear(tcur);
	tcol = 0;
	if (tnlines < TLINES)
		tnlines++;
}

static void
term_put(char c)
{
	if (c == '\n') { tnewline(); return; }
	if (c == '\r') { tcol = 0; return; }
	if (c == '\b') { if (tcol > 0) tcol--; return; }
	if (c == '\t') {
		int next = (tcol / 8 + 1) * 8;
		while (tcol < next && tcol < TCOLS) tbuf[tcur][tcol++] = ' ';
		if (tcol >= TCOLS) tnewline();
		return;
	}
	if ((unsigned char)c < ' ' || (unsigned char)c > 126)
		c = '?';
	if (tcol >= TCOLS)
		tnewline();
	tbuf[tcur][tcol++] = c;
}

/* erase the character before the cursor (editing the input line) */
static void
term_erase(void)
{
	if (tcol > 0) {
		tcol--;
		tbuf[tcur][tcol] = ' ';
	}
}

static void
term_puts(const char* s)
{
	while (*s) term_put(*s++);
}

/* the working directory the way the kernel shell shows it: the home directory
 * is ~, something below it ~/sub, anything else the absolute path */
static void
term_put_path(void)
{
	char cwd[256];
	const char* home = acc_cur_home();
	int hl = 0, i;

	fs_get_current_path(cwd);
	if (home)
		while (home[hl]) hl++;
	if (hl > 0) {
		for (i = 0; i < hl && cwd[i] == home[i]; i++)
			;
		if (i == hl && cwd[hl] == 0) { term_put('~'); return; }
		if (i == hl && cwd[hl] == '/') { term_put('~'); term_puts(cwd + hl); return; }
	}
	term_puts(cwd);
}

static void
term_prompt(void)
{
	term_puts(acc_cur_name() ? acc_cur_name() : "user");
	term_put('@');
	term_puts(acc_hostname());
	term_put(':');
	term_put_path();
	term_puts("# ");
	tin_len = 0;
}

static void
draw_term(void)
{
	if (!w_term || !term_shown || term_min)
		return;
	int r, shown = tnlines < TROWS ? tnlines : TROWS;
	int bottom = (tcur - tscroll + TLINES * 2) % TLINES;

	fill(w_term, 0, 0, term_w, term_h, C_TERM_BG);
	for (r = 0; r < shown; r++) {
		int back = shown - 1 - r;			/* lines above the bottom row */
		int ring = (bottom - back + TLINES * 2) % TLINES;
		char row[TCOLS + 1];
		int n = TCOLS;

		if (back + tscroll >= tnlines)
			continue;
		memcpy(row, tbuf[ring], TCOLS);
		while (n > 0 && row[n - 1] == ' ') n--;
		row[n] = 0;
		if (n)
			text(w_term, f_mono, TPAD, TPAD + r * term_ch, row, C_TERM_FG);
	}
	if (tscroll == 0 && !tbusy)
		fill(w_term, TPAD + tcol * term_cw, TPAD + (shown - 1) * term_ch + 1,
		     term_cw, term_ch - 2, C_TERM_CUR);
}

static void
term_clear(void)
{
	int i;

	for (i = 0; i < TLINES; i++) tline_clear(i);
	tcur = 0; tcol = 0; tnlines = 1; tscroll = 0;
}

static void
term_set_input(const char* s)
{
	while (tin_len > 0) { term_erase(); tin_len--; }
	while (*s && tin_len < TIN_MAX - 1) { tin[tin_len++] = *s; term_put(*s++); }
}

/* fullscreen programs (DOOM) */

static void
resume_desktop(void)
{
	/* a nested program ends with elf_run clearing the raw-keyboard mode and
	 * may have reprogrammed the PS/2 controller: take everything back */
	int guard;

	kb_raw_mode = 1;
	gfx_console_enable(0);
	for (guard = 0; guard < 64 && (inb(0x64) & 1); guard++)
		(void)inb(0x60);
	mouse_enable(0);
	mouse_enable(1);
	tanja_kbd_reset();
	GsRedrawScreen();
	last_sec = -1;
}

static void
run_fullscreen(const char* cmd)
{
	menu_hide();
	tanja_out_hook = NULL;
	tanja_input_poll();
	tanja_kbd_reset();
	execute_command(cmd);
	resume_desktop();
}

static void show_terminal(void);
static void on_event(GR_EVENT* ev);
static void close_window(GR_WINDOW_ID* w, int* shown, int* minimized);

/* While a command runs (pkg install can take minutes) this program is inside
 * execute_command() and could not otherwise do anything: the output would only
 * appear at the end, the pointer and clock would stop, and Ctrl+Alt+F3 would
 * never be read.  So the command's output is drawn as it arrives, and the
 * kernel's network wait loops call term_service() to keep the desktop alive. */
static uint32_t term_last_draw;
static int term_cancel, term_in_service, term_exec_base;

static void
term_hook(char c)
{
	uint32_t now = get_uptime_ms();

	term_put(c);
	if (now - term_last_draw >= 50) {
		term_last_draw = now;
		draw_term();
	}
}

static void
term_service(void)
{
	GR_EVENT ev;
	int n;

	if (term_in_service)
		return;
	term_in_service = 1;
	for (n = 0; n < 16; n++) {
		GrCheckNextEvent(&ev);
		if (ev.type == GR_EVENT_TYPE_NONE)
			break;
		if (ev.type == GR_EVENT_TYPE_KEY_DOWN) {
			/* typing is ignored while a command runs, except Ctrl+C */
			if ((ev.keystroke.modifiers & MWKMOD_CTRL) &&
			    (ev.keystroke.ch == 'c' || ev.keystroke.ch == 'C'))
				term_cancel = 1;
			continue;
		}
		on_event(&ev);		/* clicks, expose, pointer: the desktop stays usable */
	}
	term_in_service = 0;

	if (term_cancel) {
		term_cancel = 0;
		/* only a program can be stopped; a builtin command runs to its end */
		if (exec_get_depth() > term_exec_base) {
			term_puts("^C\n");
			draw_term();
			exit(130);	/* unwinds the running program back to execute_command() */
		}
	}
}

static void
term_run(const char* line)
{
	const char* p = line;
	int n = 0;
	char word[32];

	while (*p == ' ') p++;
	while (p[n] && p[n] != ' ' && n < 31) { word[n] = p[n]; n++; }
	word[n] = 0;
	if (!word[0])
		return;

	if (nx_streq(word, "clear")) { term_clear(); return; }
	if (nx_streq(word, "exit"))  { close_window(&w_term, &term_shown, &term_min); return; }
	if (nx_streq(word, "nanox")) { term_puts("nanox: already running\n"); return; }
	if (nx_streq(word, "doom") && doom_installed()) {
		run_fullscreen(p);
		return;
	}

	tbusy = 1;
	term_cancel = 0;
	term_exec_base = exec_get_depth();
	tanja_out_hook = term_hook;
	tanja_idle_hook = term_service;
	execute_command(p);
	tanja_idle_hook = NULL;
	tanja_out_hook = NULL;
	tbusy = 0;
	/* a nested program's exit clears the raw-keyboard mode and may leave
	 * the PS/2 controller in an odd state: take the keyboard back */
	kb_raw_mode = 1;
	gfx_console_enable(0);
	tanja_input_poll();
	tanja_kbd_reset();
	if (tcol != 0)
		term_put('\n');
}

static void
term_key(GR_EVENT_KEYSTROKE* k)
{
	int ch = k->ch;

	if (k->modifiers & MWKMOD_CTRL) {
		if (ch == 'l' || ch == 'L') { term_clear(); term_prompt(); }
		else if (ch == 'c' || ch == 'C') { term_puts("^C\n"); term_prompt(); }
		else if (ch == 'u' || ch == 'U') term_set_input("");
		draw_term();
		return;
	}

	if (ch == MWKEY_ENTER || ch == '\n') {
		tin[tin_len] = 0;
		term_put('\n');
		if (tin_len) {
			if (thist_n == 0 || !nx_streq(thist[(thist_n - 1) % THIST], tin)) {
				int j;
				for (j = 0; j <= tin_len; j++) thist[thist_n % THIST][j] = tin[j];
				thist_n++;
			}
			thist_pos = thist_n;
			term_run(tin);
			if (!term_shown)	/* the command was `exit` */
				return;
		}
		term_prompt();
		tscroll = 0;
	} else if (ch == MWKEY_BACKSPACE || ch == 127) {
		if (tin_len > 0) { tin_len--; term_erase(); }
	} else if (ch == MWKEY_UP) {
		if (thist_pos > 0 && thist_pos > thist_n - THIST) { thist_pos--; term_set_input(thist[thist_pos % THIST]); }
	} else if (ch == MWKEY_DOWN) {
		if (thist_pos < thist_n - 1) { thist_pos++; term_set_input(thist[thist_pos % THIST]); }
		else { thist_pos = thist_n; term_set_input(""); }
	} else if (ch == MWKEY_PAGEUP) {
		if (tscroll + TROWS < tnlines) tscroll += TROWS / 2;
	} else if (ch == MWKEY_PAGEDOWN) {
		tscroll -= TROWS / 2; if (tscroll < 0) tscroll = 0;
	} else if (ch == MWKEY_TAB) {
		/* no completion: insert a space so it never types a literal tab */
		if (tin_len < TIN_MAX - 1) { tin[tin_len++] = ' '; term_put(' '); }
	} else if (ch >= ' ' && ch <= 126) {
		if (tin_len < TIN_MAX - 1) { tin[tin_len++] = (char)ch; term_put((char)ch); tscroll = 0; }
	}
	draw_term();
	draw_bar();
}

/* system info window */

static void
draw_sys(void)
{
	if (!w_sys || !sys_shown || sys_min)
		return;
	char buf[80];
	uint32_t up = get_uptime_ms() / 1000;
	int y = 20;

	fill(w_sys, 0, 0, SYS_W, SYS_H, C_CARD);
	frame(w_sys, 0, 0, SYS_W - 1, SYS_H - 1, C_CARD_EDGE);

	text(w_sys, f_ui, PAD + 4, y, "Screen", C_ACCENT);
	sprintf(buf, "%dx%d, 32bpp", scr_w, scr_h);
	text(w_sys, f_ui, PAD + 96, y, buf, C_TEXT); y += 28;

	text(w_sys, f_ui, PAD + 4, y, "Server", C_ACCENT);
	text(w_sys, f_ui, PAD + 96, y, "Nano-X (Microwindows)", C_TEXT); y += 28;

	text(w_sys, f_ui, PAD + 4, y, "User", C_ACCENT);
	text(w_sys, f_ui, PAD + 96, y, acc_cur_name() ? acc_cur_name() : "?", C_TEXT); y += 28;

	text(w_sys, f_ui, PAD + 4, y, "Host", C_ACCENT);
	text(w_sys, f_ui, PAD + 96, y, acc_hostname(), C_TEXT); y += 28;

	text(w_sys, f_ui, PAD + 4, y, "Uptime", C_ACCENT);
	sprintf(buf, "%u:%02u:%02u", (unsigned)(up / 3600), (unsigned)((up / 60) % 60), (unsigned)(up % 60));
	text(w_sys, f_ui, PAD + 96, y, buf, C_TEXT);
}

/* opening and closing windows
 *
 * An application window exists only while the application is open.  Opening
 * one creates it fresh, in the middle of the screen and with nothing left over
 * from the last time (an empty Terminal with a new prompt), and closing it
 * destroys it.  Minimizing only hides it, so it comes back where it was. */

#define CAPTION_H	28

static void
make_term_window(void)
{
	int x = (scr_w - term_w) / 2;
	int y = (scr_h - BAR_H - term_h - CAPTION_H) / 2 + CAPTION_H;

	if (y < CAPTION_H) y = CAPTION_H;
	w_term = GrNewWindowEx(GR_WM_PROPS_CAPTION | GR_WM_PROPS_CLOSEBOX,
			       "Terminal", GR_ROOT_WINDOW_ID, x, y, term_w, term_h, C_TERM_BG);
	GrSelectEvents(w_term, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_CLOSE_REQ |
			       GR_EVENT_MASK_KEY_DOWN | GR_EVENT_MASK_BUTTON_DOWN);
}

static void
make_sys_window(void)
{
	int x = (scr_w - SYS_W) / 2;
	int y = (scr_h - BAR_H - SYS_H - CAPTION_H) / 2 + CAPTION_H;

	if (y < CAPTION_H) y = CAPTION_H;
	w_sys = GrNewWindowEx(GR_WM_PROPS_CAPTION | GR_WM_PROPS_CLOSEBOX,
			      "System Info", GR_ROOT_WINDOW_ID, x, y, SYS_W, SYS_H, C_CARD);
	GrSelectEvents(w_sys, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_CLOSE_REQ |
			      GR_EVENT_MASK_BUTTON_DOWN | GR_EVENT_MASK_KEY_DOWN);
}

static void
term_reset(void)
{
	term_clear();
	memset(thist, 0, sizeof thist);
	thist_n = thist_pos = 0;
	tin_len = 0;
	term_prompt();
}

static void
show_terminal(void)
{
	if (!term_shown) {			/* not open: a new window, a new session */
		term_reset();
		make_term_window();
		GrMapWindow(w_term);
		term_shown = 1;
		term_min = 0;
	} else if (term_min) {			/* minimized: back exactly as it was */
		GrMapWindow(w_term);
		term_min = 0;
	}
	GrRaiseWindow(w_term);
	GrSetFocus(w_term);
	draw_term();
	draw_bar();
}

static void
show_sys(void)
{
	if (!sys_shown) {
		make_sys_window();
		GrMapWindow(w_sys);
		sys_shown = 1;
		sys_min = 0;
	} else if (sys_min) {
		GrMapWindow(w_sys);
		sys_min = 0;
	}
	GrRaiseWindow(w_sys);
	GrSetFocus(w_sys);
	draw_sys();
	draw_bar();
}

/* a click on an open application's taskbar button: a window on screen is
 * minimized, a minimized one comes back where it was */
static void
toggle_window(GR_WINDOW_ID w, int* minimized, void (*open)(void))
{
	if (!*minimized) {
		GrUnmapWindow(w);
		*minimized = 1;
		draw_bar();
	} else {
		open();
	}
}

/* the close box (or `exit`): the window is destroyed and its taskbar button goes */
static void
close_window(GR_WINDOW_ID* w, int* shown, int* minimized)
{
	if (*w)
		GrDestroyWindow(*w);
	*w = 0;
	*shown = 0;
	*minimized = 0;
	draw_bar();
}

/* events */

static void
menu_activate(int item)
{
	int id = menu_ids[item];

	menu_hide();
	if (tbusy && (id == MI_DOOM || id == MI_QUIT))
		return;		/* not while a command is still running in the Terminal */
	switch (id) {
	case MI_TERM: show_terminal(); break;
	case MI_DOOM: run_fullscreen("doom"); break;
	case MI_SYS:  show_sys(); break;
	default:      running = 0; break;
	}
}

static void
on_click(int rx, int ry)
{
	if (menu_open) {
		int it = menu_item_at(rx, ry);

		if (it >= 0) { menu_activate(it); return; }
		if (it == -1) return;			/* header: keep the menu */
		menu_hide();				/* click outside closes it */
		if (ry >= scr_h - BAR_H && rx >= START_X && rx < START_X + START_W)
			return;				/* ...and a click on Applications just toggles */
	}

	if (ry >= scr_h - BAR_H) {
		int slot = 0;

		if (rx >= START_X && rx < START_X + START_W) { menu_show(); return; }
		if (term_shown) {
			if (rx >= btn_x(slot) && rx < btn_x(slot) + BTN_W) { toggle_window(w_term, &term_min, show_terminal); return; }
			slot++;
		}
		if (sys_shown) {
			if (rx >= btn_x(slot) && rx < btn_x(slot) + BTN_W) { toggle_window(w_sys, &sys_min, show_sys); return; }
		}
	}
}

static void
on_tick(void)
{
	struct now n;

	rtc_now(&n);
	if (n.s != last_sec) {
		last_sec = n.s;
		if (n.s == 0 || n.valid == 0 || 1) {
			draw_desk_clock();
			draw_bar();
		}
		if (sys_shown)
			draw_sys();
	}
}

static void
on_event(GR_EVENT* ev)
{
	switch (ev->type) {
	case GR_EVENT_TYPE_EXPOSURE: {
		GR_WINDOW_ID w = ev->exposure.wid;

		if (w == w_desk)	draw_wallpaper();
		else if (w == w_bar)	draw_bar();
		else if (w == w_menu)	draw_menu();
		else if (w == w_term)	draw_term();
		else if (w == w_sys)	draw_sys();
		break;
	}

	case GR_EVENT_TYPE_TIMER:
		if (ev->timer.tid == timer_tick)
			on_tick();
		break;

	case GR_EVENT_TYPE_BUTTON_DOWN:
		on_click(ev->button.rootx, ev->button.rooty);
		break;

	case GR_EVENT_TYPE_MOUSE_MOTION:
	case GR_EVENT_TYPE_MOUSE_POSITION:
		if (menu_open) {
			int it = menu_item_at(ev->mouse.rootx, ev->mouse.rooty);

			if (it < 0) it = -1;
			if (it != menu_hover) { menu_hover = it; draw_menu(); }
		}
		break;

	case GR_EVENT_TYPE_KEY_DOWN:
		if (ev->keystroke.ch == MWKEY_ESCAPE && menu_open) {
			menu_hide();
			break;
		}
		if (ev->keystroke.wid == w_term && term_shown && !term_min)
			term_key(&ev->keystroke);
		break;

	case GR_EVENT_TYPE_FOCUS_IN:
	case GR_EVENT_TYPE_FOCUS_OUT:
		draw_bar();
		break;

	case GR_EVENT_TYPE_CLOSE_REQ:
		/* the close box hides a window; only Quit leaves the desktop */
		if (ev->general.wid == w_term)      close_window(&w_term, &term_shown, &term_min);
		else if (ev->general.wid == w_sys)  close_window(&w_sys, &sys_shown, &sys_min);
		break;

	case GR_EVENT_TYPE_ERROR:
		print("nanox: server error\n");
		break;

	default:
		break;
	}
}

/* the desktop */

static void
run_desktop(void)
{
	GR_SCREEN_INFO si;
	GR_WINDOW_INFO wi;
	GR_SIZE tw, th, tb;

	if (GrOpen() < 0) {
		print("nanox: cannot start the server\n");
		return;
	}

	GrGetScreenInfo(&si);
	scr_w = si.cols;
	scr_h = si.rows;

	gc = GrNewGC();
	GrSetGCUseBackground(gc, GR_FALSE);	/* text without a box behind it */
	/* The two compiled-in bitmap fonts are the only ones available. */
	f_ui = GrCreateFont(GR_FONT_SYSTEM_VAR, 0, NULL);
	f_mono = GrCreateFont(GR_FONT_SYSTEM_FIXED, 0, NULL);
	if (f_ui) GrSetGCFont(gc, f_ui);

	GrSetGCFont(gc, f_mono);
	GrGetGCTextSize(gc, "M", 1, GR_TFASCII, &tw, &th, &tb);
	term_cw = tw > 0 ? (int)tw : 8;
	term_ch = th > 0 ? (int)th + 3 : 16;
	term_w = TCOLS * term_cw + 2 * TPAD;
	term_h = TROWS * term_ch + 2 * TPAD;
	if (term_w > scr_w - 40) term_w = scr_w - 40;

	/* wallpaper: an undecorated window of our own (the built-in window
	 * manager consumes the root window's exposure) */
	w_desk = GrNewWindowEx(GR_WM_PROPS_NODECORATE | GR_WM_PROPS_NOFOCUS,
			       NULL, GR_ROOT_WINDOW_ID, 0, 0, scr_w, scr_h, C_TOP);
	GrSelectEvents(w_desk, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
			       GR_EVENT_MASK_TIMER | GR_EVENT_MASK_MOUSE_MOTION);
	GrMapWindow(w_desk);

	w_bar = GrNewWindowEx(GR_WM_PROPS_NODECORATE | GR_WM_PROPS_NOFOCUS,
			      NULL, GR_ROOT_WINDOW_ID, 0, scr_h - BAR_H, scr_w, BAR_H, C_BAR);
	GrSelectEvents(w_bar, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
			      GR_EVENT_MASK_FOCUS_IN | GR_EVENT_MASK_FOCUS_OUT);
	GrMapWindow(w_bar);

	menu_layout();
	w_menu = GrNewWindowEx(GR_WM_PROPS_NODECORATE | GR_WM_PROPS_NOFOCUS,
			       NULL, GR_ROOT_WINDOW_ID, START_X, scr_h - BAR_H - menu_h - 6,
			       MENU_W, menu_h, C_CARD);
	GrSelectEvents(w_menu, GR_EVENT_MASK_EXPOSURE | GR_EVENT_MASK_BUTTON_DOWN |
			       GR_EVENT_MASK_MOUSE_MOTION | GR_EVENT_MASK_MOUSE_POSITION);
	/* not mapped until Applications is clicked */

	GrSelectEvents(GR_ROOT_WINDOW_ID, GR_EVENT_MASK_KEY_DOWN);
	timer_tick = GrCreateTimer(w_desk, 250);
	(void)wi;

	GrFlush();

	while (running) {
		GR_EVENT ev;

		GrGetNextEvent(&ev);
		on_event(&ev);
	}

	GrDestroyTimer(timer_tick);
	GrClose();
}

/* entry point */

#define NANOX_STACK_BYTES (256 * 1024)
static unsigned char nanox_stack[NANOX_STACK_BYTES] __attribute__((aligned(16)));

/* not static: main() reaches it through the asm below, which the compiler
 * cannot see when deciding what to keep */
void
nanox_run(void)
{
	tanja_screen_takeover();
	run_desktop();
	tanja_screen_release();
}

/* the kernel calls main(args) on its own stack: switch to ours first */
void
main(char* args)
{
	(void)args;

	tanja_kbd_reset();
	running = 1;
	tanja_out_hook = NULL;

	__asm__ volatile (
		"movl %%esp, %%esi\n\t"
		"movl %0, %%esp\n\t"
		"call nanox_run\n\t"
		"movl %%esi, %%esp\n\t"
		:
		: "r"((uint32_t)(nanox_stack + NANOX_STACK_BYTES - 16))
		: "esi", "eax", "ecx", "edx", "cc", "memory");
}
