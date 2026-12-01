/* sys/select.h - libc de BASIC-OS: fd_set existe, select() no espera nada (no hay sockets) */
#ifndef _BOS_SYS_SELECT_H
#define _BOS_SYS_SELECT_H
#include <sys/time.h>
#define FD_SETSIZE 64
typedef struct { unsigned long fds_bits[FD_SETSIZE / (8 * sizeof(unsigned long))]; } fd_set;
#define FD_ZERO(s)    __builtin_memset((s), 0, sizeof(fd_set))
#define FD_SET(d, s)  ((s)->fds_bits[(d) / 64] |= 1ul << ((d) % 64))
#define FD_CLR(d, s)  ((s)->fds_bits[(d) / 64] &= ~(1ul << ((d) % 64)))
#define FD_ISSET(d, s) (((s)->fds_bits[(d) / 64] >> ((d) % 64)) & 1)
int select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t);
#endif
