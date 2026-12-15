/* Force-included (-include) into this module's own sources only. */
#ifndef YAUL_SRL_PRELUDE_H
#define YAUL_SRL_PRELUDE_H

#ifndef __ASSEMBLER__
#include <yaul_compat/cdefs.h>

#ifndef __cplusplus
#include <stdarg.h>
#include <stddef.h>
#include <sys/types.h>

void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void *memalign(size_t, size_t);
void free(void *);
void abort(void) __attribute__ ((__noreturn__));
int sprintf(char *, const char *, ...);
int snprintf(char *, size_t, const char *, ...);
int vsnprintf(char *, size_t, const char *, va_list);
#endif /* !__cplusplus */
#endif /* !__ASSEMBLER__ */

#endif /* YAUL_SRL_PRELUDE_H */
