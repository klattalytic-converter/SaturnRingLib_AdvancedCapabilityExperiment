/*
 * duck_malloc/duck_calloc/duck_free for LIBHFB.A and LIBDXL.A on the SRL heap.
 * Replaces DUKMEM.C (SBL MEM_* pool at a fixed MEMLOW address).
 */
#include <stddef.h>
#include <stdint.h>

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void free(void *ptr);

#define TM_CACHE_THROUGH 0x20000000UL
#define TM_CACHE_PURGE   0x40000000UL
#define TM_CACHE_LINE    16UL

static void *tm_uncached(void *ptr, unsigned long size)
{
	uintptr_t line;
	uintptr_t end;

	if (ptr == NULL) return NULL;

	line = (uintptr_t)ptr & ~(TM_CACHE_LINE - 1);
	end = (uintptr_t)ptr + size;
	/* a write to 0x40000000|addr purges the 16-byte cache line at addr */
	for (; line < end; line += TM_CACHE_LINE)
		*(volatile uint32_t *)(TM_CACHE_PURGE | line) = 0;

	return (void *)((uintptr_t)ptr | TM_CACHE_THROUGH);
}

void *duck_malloc(unsigned long size)
{
	return tm_uncached(malloc(size), size);
}

void *duck_calloc(unsigned long count, unsigned long size)
{
	return tm_uncached(calloc(count, size), count * size);
}

void duck_free(void *ptr)
{
	if (ptr == NULL) return;
	free((void *)((uintptr_t)ptr & ~TM_CACHE_THROUGH));
}
