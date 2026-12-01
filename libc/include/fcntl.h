/* fcntl.h - libc de BASIC-OS: open() con los valores de Linux */
#ifndef _BOS_FCNTL_H
#define _BOS_FCNTL_H
#include <sys/types.h>

#define O_RDONLY  0
#define O_WRONLY  1
#ifndef O_RDWR
#define O_RDWR    2
#endif
#define O_CREAT   0100
#define O_EXCL    0200
#define O_TRUNC   01000
#define O_APPEND  02000
#define O_NONBLOCK 04000
#define O_CLOEXEC 02000000
#define O_BINARY  0

int open(const char *path, int flags, ...);
int creat(const char *path, mode_t mode);

#endif
