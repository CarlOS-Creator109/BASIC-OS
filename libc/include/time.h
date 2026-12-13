/* time.h - libc de BASIC-OS. Todavia no hay reloj de calendario: time() cuenta segundos desde el arranque. */
#ifndef _BOS_TIME_H
#define _BOS_TIME_H
#include <stddef.h>

typedef long time_t;
typedef long clock_t;
#define CLOCKS_PER_SEC 1000

struct tm {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
};

time_t  time(time_t *t);
clock_t clock(void);
struct tm *gmtime(const time_t *t);
struct tm *localtime(const time_t *t);
time_t  mktime(struct tm *tm);
struct tm *gmtime_r(const time_t *t, struct tm *out);
struct tm *localtime_r(const time_t *t, struct tm *out);
double  difftime(time_t a, time_t b);     /* en libm.o (usa double) */
size_t  strftime(char *s, size_t max, const char *fmt, const struct tm *t);
char   *asctime(const struct tm *t);
char   *ctime(const time_t *t);

/* relojes POSIX: los dos cuentan desde el arranque (todavia no hay reloj de calendario) */
struct timespec { time_t tv_sec; long tv_nsec; };
typedef int clockid_t;
#define CLOCK_REALTIME  0
#define CLOCK_MONOTONIC 1
#define _POSIX_TIMERS 1
#define _POSIX_MONOTONIC_CLOCK 1
int clock_gettime(clockid_t id, struct timespec *ts);
int nanosleep(const struct timespec *req, struct timespec *rem);

#endif
