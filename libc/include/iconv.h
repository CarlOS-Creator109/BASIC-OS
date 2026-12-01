/* iconv.h - libc de BASIC-OS: UTF-8, ASCII, ISO-8859-1/LATIN1, WINDOWS-1252 (como latin1) y UCS-4/UTF-32 */
#ifndef _BOS_ICONV_H
#define _BOS_ICONV_H
#include <stddef.h>
typedef void *iconv_t;
iconv_t iconv_open(const char *to, const char *from);
size_t  iconv(iconv_t cd, char **in, size_t *inleft, char **out, size_t *outleft);
int     iconv_close(iconv_t cd);
#endif
