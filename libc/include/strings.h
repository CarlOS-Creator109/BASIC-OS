/* strings.h - libc de BASIC-OS */
#ifndef _BOS_STRINGS_H
#define _BOS_STRINGS_H
#include <stddef.h>

int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);

#endif
