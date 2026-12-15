/*
 * The benchmark kernel: one small job that the SH-1 and the SH-2 both run from the same C file.
 *
 * "Transform a vertex": three 16-bit dot products (a 3x3 matrix times (x, y, z)), the three
 * results shifted down 12 bits, and folded into a running checksum. It is what a 3D game does
 * for every vertex of every model, so a faster chip draws more triangles.
 *
 * The checksum is a sum, so the order does not matter: two CPUs can each take half of the
 * vertices and add their checksums, and the total is the same as one CPU doing all of them. That
 * is how the demo proves every configuration did the same work.
 *
 * bench_core.c is compiled twice: for the SH-1 (the module, sh1/bench) and for the SH-2 (the demo
 * disc). It is the one place where the SH-2 program carries a copy of SH-1 code, because the
 * comparison needs the same code on both chips.
 */
#ifndef BENCH_CORE_H
#define BENCH_CORE_H

#include <stdint.h>

/* Vertices per input record, and what a record holds (it fits one 2048-byte CD-Block sector). */
#define BENCH_VERTICES 256

typedef struct {
        uint16_t reps;                  /* how many times to run over the vertices */
        uint16_t count;                 /* how many vertices (at most BENCH_VERTICES) */
        int16_t matrix[9];              /* Q12, row by row */
        int16_t vertex[BENCH_VERTICES * 3];
        uint16_t pad;                   /* copro_put() wants a multiple of 4 bytes */
} bench_in;                             /* 2 + 2 + 18 + 1536 + 2 = 1560 bytes */

/* Transforms `n` vertices (x, y, z as int16) and returns `acc` plus their checksum. */
uint32_t bench_transform(const int16_t *vertex, const int16_t matrix[9], int n, uint32_t acc);

#endif
