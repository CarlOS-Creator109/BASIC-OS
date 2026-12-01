/* locale.h - libc de BASIC-OS: solo existe la locale "C" */
#ifndef _BOS_LOCALE_H
#define _BOS_LOCALE_H
#define LC_ALL 0
#define LC_COLLATE 1
#define LC_CTYPE 2
#define LC_MONETARY 3
#define LC_NUMERIC 4
#define LC_TIME 5
#define LC_MESSAGES 6
struct lconv { char *decimal_point, *thousands_sep, *grouping; };
char *setlocale(int cat, const char *loc);
struct lconv *localeconv(void);
#endif
