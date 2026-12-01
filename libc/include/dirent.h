/* dirent.h - libc de BASIC-OS: la carpeta se lee entera al abrirla (K->dir) */
#ifndef _BOS_DIRENT_H
#define _BOS_DIRENT_H
#include <sys/types.h>
#define DT_UNKNOWN 0
#define DT_DIR     4
#define DT_REG     8
struct dirent { ino_t d_ino; unsigned char d_type; char d_name[256]; };
typedef struct _bos_dir DIR;
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);
void rewinddir(DIR *d);
#endif
