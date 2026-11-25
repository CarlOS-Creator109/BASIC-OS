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

#endif
