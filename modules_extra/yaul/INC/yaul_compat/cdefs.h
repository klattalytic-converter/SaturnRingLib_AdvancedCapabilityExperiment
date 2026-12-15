/* The vendored Yaul headers include this file in place of <sys/cdefs.h>.
 * SRL's include order finds newlib's sys/cdefs.h, which lacks a few Yaul
 * macros. Putting Yaul's own sys/cdefs.h first would change what every SRL
 * source sees, so only the missing macros are added here. */
#ifndef YAUL_COMPAT_CDEFS_H
#define YAUL_COMPAT_CDEFS_H

#include <sys/cdefs.h>

/* newlib's definition contains the inline keyword. Yaul writes the macro
 * after "static inline", where only the attribute is valid. No newlib or
 * libstdc++ header uses the macro itself. */
#undef __always_inline
#define __always_inline __attribute__ ((__always_inline__))

#ifndef __register
#if defined(__cplusplus) && (__cplusplus >= 201703L)
/* C++17 removed the register keyword */
#define __register
#else
#define __register register
#endif
#endif

#ifndef __BEGIN_ASM
#define __BEGIN_ASM
#endif

#ifndef __END_ASM
#define __END_ASM
#endif

#ifndef __declare_asm
#define __declare_asm(...) __asm__ volatile (__VA_ARGS__)
#endif

#ifndef __interrupt_handler
#define __interrupt_handler __attribute__ ((interrupt_handler))
#endif

#ifndef __no_reorder
#define __no_reorder __attribute__ ((no_reorder))
#endif

#endif /* YAUL_COMPAT_CDEFS_H */
