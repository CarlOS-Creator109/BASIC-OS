/* setjmp.h - libc de BASIC-OS. Guarda rbx, rbp, r12-r15, rsp y la vuelta (libc.c). No guarda la mascara de
 * senales (no hay): sigsetjmp/siglongjmp son lo mismo. Lo usa Duktape (el JavaScript de NetSurf) para sus errores. */
#ifndef _BOS_SETJMP_H
#define _BOS_SETJMP_H
typedef long jmp_buf[8];
typedef long sigjmp_buf[8];
int  setjmp(jmp_buf b) __attribute__((returns_twice));
void longjmp(jmp_buf b, int v) __attribute__((noreturn));
int  _setjmp(jmp_buf b) __attribute__((returns_twice));
void _longjmp(jmp_buf b, int v) __attribute__((noreturn));
#define sigsetjmp(b, s)  setjmp(b)
#define siglongjmp(b, v) longjmp(b, v)
#endif
