/* signal.h - libc de BASIC-OS: no hay senales; signal() se acepta y no hace nada */
#ifndef _BOS_SIGNAL_H
#define _BOS_SIGNAL_H
typedef void (*sighandler_t)(int);
typedef int sig_atomic_t;
#define SIG_DFL ((sighandler_t)0)
#define SIG_IGN ((sighandler_t)1)
#define SIG_ERR ((sighandler_t)-1)
#define SIGINT 2
#define SIGILL 4
#define SIGABRT 6
#define SIGFPE 8
#define SIGSEGV 11
#define SIGPIPE 13
#define SIGTERM 15
sighandler_t signal(int sig, sighandler_t h);
int raise(int sig);
#endif
