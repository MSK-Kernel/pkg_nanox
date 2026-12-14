/*
 * sys/time.h - the sliver of <sys/time.h> Microwindows needs on TanjaOS.
 *
 * TanjaOS has gettimeofday() in its kernel C library (declared in
 * <time.h>) but no <sys/time.h>, so this header provides just the structs.
 */
#ifndef TANJA_SYS_TIME_H
#define TANJA_SYS_TIME_H

#include <stdint.h>

#ifndef _TANJA_TIMEVAL
#define _TANJA_TIMEVAL
struct timeval {
    long tv_sec;
    long tv_usec;
};
struct timezone {
    int tz_minuteswest;
    int tz_dsttime;
};
#endif

int gettimeofday(struct timeval* tv, struct timezone* tz);

#endif
