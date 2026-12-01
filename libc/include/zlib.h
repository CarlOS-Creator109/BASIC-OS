/* zlib.h - libc de BASIC-OS: solo DEScompresion (inflate de deflate/zlib/gzip, en libc/inflate.c).
 * gzopen/gzread/gzgets leen un archivo .gz o uno normal (como zlib). No hay compresion (deflate/gzwrite). */
#ifndef _BOS_ZLIB_H
#define _BOS_ZLIB_H
#include <stddef.h>
typedef unsigned char Bytef;
typedef unsigned int  uInt;
typedef unsigned long uLong;
typedef void *voidpf;
typedef voidpf (*alloc_func)(voidpf opaque, uInt items, uInt size);
typedef void   (*free_func)(voidpf opaque, voidpf address);
typedef struct z_stream_s {
    const Bytef *next_in; uInt avail_in; uLong total_in;
    Bytef *next_out; uInt avail_out; uLong total_out;
    const char *msg; void *state;
    alloc_func zalloc; free_func zfree; voidpf opaque;
    int data_type; uLong adler, reserved;
} z_stream;
typedef z_stream *z_streamp;
#define Z_NULL 0
#define Z_OK 0
#define Z_STREAM_END 1
#define Z_NEED_DICT 2
#define Z_ERRNO (-1)
#define Z_STREAM_ERROR (-2)
#define Z_DATA_ERROR (-3)
#define Z_MEM_ERROR (-4)
#define Z_BUF_ERROR (-5)
#define Z_NO_FLUSH 0
#define Z_SYNC_FLUSH 2
#define Z_FINISH 4
#define MAX_WBITS 15
int inflateInit2(z_streamp s, int window_bits);
#define inflateInit(s) inflateInit2((s), MAX_WBITS)
int inflate(z_streamp s, int flush);
int inflateEnd(z_streamp s);
int inflateReset(z_streamp s);
/* descomprime todo de una vez: deflate puro (fmt 0), zlib (1), gzip (2) o detecta zlib/gzip (-1). 0 = bien */
int bos_inflate(const unsigned char *in, size_t inlen, int fmt, unsigned char **out, size_t *outlen);

typedef void *gzFile;
gzFile gzopen(const char *path, const char *mode);
int    gzread(gzFile f, void *buf, unsigned len);
char  *gzgets(gzFile f, char *buf, int len);
int    gzgetc(gzFile f);
int    gzeof(gzFile f);
int    gzclose(gzFile f);
#endif
