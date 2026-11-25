/* assert.h - libc de BASIC-OS. Se puede incluir varias veces (como pide el estandar). */
#undef assert
#ifdef NDEBUG
#define assert(x) ((void)0)
#else
void __bos_assert(const char *expr, const char *file, int line, const char *fn);
#define assert(x) ((x) ? (void)0 : __bos_assert(#x, __FILE__, __LINE__, __func__))
#endif
