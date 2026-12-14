/*
 * tanja_compat.h - force-included in every Nano-X translation unit.
 *
 * Microwindows expects a handful of POSIX declarations that TanjaOS does not
 * ship in /usr/include.  Rather than shadowing the real headers with edited
 * copies, the few missing pieces are declared here and implemented in
 * tanja_os.c on top of the kernel API.
 */
#ifndef TANJA_COMPAT_H
#define TANJA_COMPAT_H

#include <stddef.h>
#include <stdarg.h>

/* <unistd.h> access() modes: TanjaOS has no permissions for a plain read,
 * so access() only answers "does this path exist" */
#ifndef F_OK
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#endif

int access(const char* path, int mode);

/* defined by the kernel libc, but not declared by the std-include <stdio.h>;
 * GCC 14 rejects implicit declarations */
int vsprintf(char* str, const char* fmt, va_list ap);

/* <sys/stat.h> mkdir() mode argument is ignored by the kernel */
#ifndef S_IRWXU
#define S_IRWXU 0700
#endif

#endif /* TANJA_COMPAT_H */
