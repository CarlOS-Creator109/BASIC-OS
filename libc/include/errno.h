/* errno.h - libc de BASIC-OS (un solo hilo por ahora: errno es una variable global) */
#ifndef _BOS_ERRNO_H
#define _BOS_ERRNO_H

extern int errno;

#define EPERM    1
#define ENOENT   2
#define EIO      5
#define EBADF    9
#define EAGAIN  11
#define ENOMEM  12
#define EACCES  13
#define EFAULT  14
#define EBUSY   16
#define EEXIST  17
#define ENOTDIR 20
#define EISDIR  21
#define EINVAL  22
#define EMFILE  24
#define EFBIG   27
#define ENOSPC  28
#define ESPIPE  29
#define EROFS   30
#define EDOM    33
#define ERANGE  34
#define ENOSYS  38
#define ENOTSUP 95

#ifndef E2BIG
#define E2BIG   7
#endif
#ifndef EILSEQ
#define EILSEQ  84
#endif
#ifndef EAFNOSUPPORT
#define EAFNOSUPPORT 97
#endif
#ifndef ENOTDIR
#define ENOTDIR 20
#endif
#ifndef EISDIR
#define EISDIR  21
#endif
#ifndef EAGAIN
#define EAGAIN  11
#endif
#ifndef EINTR
#define EINTR   4
#endif

#ifndef ENAMETOOLONG
#define ENAMETOOLONG 36
#endif
#ifndef ENOTEMPTY
#define ENOTEMPTY 39
#endif
#ifndef ENOSPC
#define ENOSPC 28
#endif
#ifndef EPERM
#define EPERM 1
#endif
#ifndef EACCES
#define EACCES 13
#endif

#endif
