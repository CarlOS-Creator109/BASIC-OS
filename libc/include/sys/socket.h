/* sys/socket.h - libc de BASIC-OS: solo los tipos (no hay sockets POSIX: la red es BN/BNM) */
#ifndef _BOS_SYS_SOCKET_H
#define _BOS_SYS_SOCKET_H
#include <errno.h>
#include <stdint.h>
typedef unsigned int   socklen_t;
typedef unsigned short sa_family_t;
#define AF_UNSPEC 0
#define AF_INET   2
#define AF_INET6  10
#define PF_INET   AF_INET
#define PF_INET6  AF_INET6
#define SOCK_STREAM 1
#define SOCK_DGRAM  2
struct sockaddr { sa_family_t sa_family; char sa_data[14]; };
struct sockaddr_storage { sa_family_t ss_family; char __ss_pad[126]; };
#endif
