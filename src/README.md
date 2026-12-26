# Nano-X (Microwindows) for TanjaOS

A port of Microwindows 0.96pre to TanjaOS: the Nano-X server, the engine and
the built-in `nanowm` window manager are compiled **into the client** (linked
`NONETWORK` build), so `nanox` is a single freestanding ET_REL applet with no
extra process, no sockets and no shared libraries. It links only against
symbols the kernel already exports.

The binary is **not** part of the TanjaOS tree. It ships as a package from
`github.com/MSK-Kernel/pkg_nanox` (see *Packaging* below).

## What is in here

| path | contents |
| --- | --- |
| `mw/engine/` | Microwindows drawing engine, fonts, regions, blitters |
| `mw/nanox/` | server (`srv*.c`) and client API (`nx*.c`), linked together |
| `mw/demos/nanowm/` | the window manager, built into the client |
| `mw/drivers/` | unmodified upstream drivers (keymap, etc.) |
| `tanja/scr_tanja.c` | 32bpp linear framebuffer screen driver |
| `tanja/mou_tanja.c` | PS/2 mouse packet assembler (absolute position) |
| `tanja/kbd_tanja.c` | PS/2 set-1 scancode to MWKEY keyboard driver |
| `tanja/tanja_os.c` | OS glue: input pump, clock, screen ownership, shims |
| `nanox_main.c` | the desktop: wallpaper and clock, taskbar, Applications menu, Terminal, System Info, DOOM launcher |

## Build

```sh
cd nanox                       # this directory
make KINC=/path/to/tanjaos/include STDINC=/path/to/pkg_tcc/src/std-include
# -> build/nanox   (~230 KB, one ET_REL ELF32 object)
```

Inside a TanjaOS tree (`ports/nanox`) plain `make` works, because `KINC` and
`STDINC` default to the old in-tree locations. Needs gcc with `-m32` and `ld`
(`-m elf_i386`). Nothing in `kernel/` is modified by this port, but the kernel
must export `tanja_out_hook` (Terminal output capture).

## Run

`nanox` needs a linear framebuffer, so boot TanjaOS in a graphics mode (the
default GRUB entry asks for 1024x768x32). Then:

```sh
pkg install nanox
nanox
```

*Quit* in the Applications menu leaves the desktop. Ctrl+Alt+F3 is handled by the
kernel (it needs `tanja_hotkey_feed`): from anywhere it goes to a fresh login, then
the shell. The Applications menu lists
Terminal, System Info and, only when it is installed, DOOM. Typing `doom` in the
Terminal (or choosing it in the menu) gives the whole screen to DOOM and brings
the desktop back when it quits.

## Notes on the port

* **Screen ownership.** On start the port turns the kernel console off
  (`gfx_console_enable(0)`) and sets `kb_raw_mode = 1` so the kernel's Ctrl+C
  sniffer stops draining port 0x60; the PS/2 stream belongs to the desktop.
  Both are restored on exit.
* **Input.** There is no IRQ handler for the keyboard, so `tanja_input_poll()`
  drains the i8042 once per server poll and feeds either the mouse assembler or
  the keyboard queue. Mouse motion is tracked as an absolute position from the
  relative PS/2 packets.
* **Fonts.** Only the two compiled-in bitmap fonts exist on a fresh system
  (`GR_FONT_SYSTEM_VAR` 11x13 and `GR_FONT_SYSTEM_FIXED` 6x13) and a builtin
  font cannot be resized: asking `GrCreateFont` for a height returns a 0-size
  fallback and text silently disappears. Use height 0. The big clock digits are
  drawn as seven-segment rectangles instead of a scaled font.
* **Desktop backdrop.** With `nanowm` built in, the window manager consumes the
  root window's exposure event, so drawing the wallpaper on `GR_ROOT_WINDOW_ID`
  never happens. The desktop uses its own undecorated full-screen window as the
  backdrop.
* **Memory.** The whole desktop lives in the kernel heap. A `realloc()` bug in
  `kernel/libc.c` (growing a block absorbed the entire free neighbour, so one
  small growth ate the 16 MiB arena and every later `malloc` failed) made the
  desktop die with "out of memory"; it is fixed in the kernel.

## Packaging (`github.com/MSK-Kernel/pkg_nanox`)

`pkg` fetches a package by name from a flat repository:

* default: `https://raw.githubusercontent.com/MSK-Kernel/pkg_<name>/main/<name>`
* override: `$PKG_REPO` or `/etc/pkg.repo`, then `$PKG_REPO/<name>`

so the repo needs one file, `nanox`, at its root. `pkg install nanox` downloads
it to `/usr/bin/nanox.o` and records it in `/var/pkg/nanox`, which is what
`pkg remove nanox` uses later.

```sh
cd ports/nanox
make
cp build/nanox /tmp/pkg_nanox/nanox

cd /tmp/pkg_nanox
git init
git add nanox README.md
git commit -m "nanox: Nano-X desktop for TanjaOS"
git branch -M main
git remote add origin git@github.com:MSK-Kernel/pkg_nanox.git
git push -u origin main
```

Optional extras the client understands:

* `lib/` - shared objects copied to `/lib` (see the pkg lib support)
* `include/` - headers copied to `/usr/include`

Test without pushing by serving the directory and pointing `PKG_REPO` at it:

```sh
python3 -m http.server 8000 --directory /tmp        # serves /tmp/pkg_nanox/nanox
# in the guest:
export PKG_REPO=http://10.0.2.2:8000/pkg_nanox
pkg install nanox
```

## Windows and the taskbar

- Opening an application (Applications menu) creates its window fresh: in the middle
  of the screen, and the Terminal starts empty with a new prompt and no history.
- Clicking an open application's taskbar button minimizes it (the button stays,
  dimmed); clicking it again restores the window where you left it, with its contents.
- Closing an application (close box, or `exit` in the Terminal) destroys the window and
  removes its button. Opening it again starts from scratch.
- In the Terminal a backspace in a command's output only moves the cursor left, as on
  a real terminal, so progress displays such as pkg's percentage update in place.
