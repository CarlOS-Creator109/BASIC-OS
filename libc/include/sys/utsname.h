/* sys/utsname.h - libc de BASIC-OS */
#ifndef _BOS_SYS_UTSNAME_H
#define _BOS_SYS_UTSNAME_H
struct utsname { char sysname[65], nodename[65], release[65], version[65], machine[65]; };
int uname(struct utsname *u);
#endif
