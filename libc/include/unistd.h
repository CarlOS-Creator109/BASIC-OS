/* unistd.h - libc de BASIC-OS: lo minimo de POSIX sobre los descriptores del kernel (K->f_open...).
 * 0, 1 y 2 son la entrada (vacia), la consola y la consola. */
#ifndef _BOS_UNISTD_H
#define _BOS_UNISTD_H
#include <stddef.h>
#include <sys/types.h>

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif
#define STDIN_FILENO  0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 1

ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
off_t   lseek(int fd, off_t off, int whence);
int     close(int fd);
ssize_t pread(int fd, void *buf, size_t n, off_t off);
ssize_t pwrite(int fd, const void *buf, size_t n, off_t off);
int     unlink(const char *path);
int     access(const char *path, int mode);
int     ftruncate(int fd, off_t len);
unsigned sleep(unsigned sec);
int     usleep(unsigned usec);
pid_t   getpid(void);
int     isatty(int fd);
char   *getcwd(char *buf, size_t n);
int     rmdir(const char *path);
int     dup(int fd);

#endif
