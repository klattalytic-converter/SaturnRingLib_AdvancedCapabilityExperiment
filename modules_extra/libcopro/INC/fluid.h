/*
 * The record formats of the fluid module: what the SH-2 sends and what the SH-1 answers.
 * Plain integers, no pointers, so both CPUs read the same bytes (the SH-1 and SH-2 are both
 * big-endian). Each record fills part of one 2048-byte CD-Block sector.
 */
#ifndef LIBCOPRO_FLUID_H
#define LIBCOPRO_FLUID_H

#include <stdint.h>

#define FLUID_MAX 128
#define FLUID_MAGIC_IN 0x464C5531u      /* "FLU1" */
#define FLUID_MAGIC_OUT 0x464C4F31u     /* "FLO1" */

/* Box size in pixels; the water lives in a box of this size that the player tilts. */
#define FLUID_BOX_W 176
#define FLUID_BOX_H 128

typedef struct {
        uint32_t magic;
        uint16_t command;       /* 1: refill the box with `count` particles */
        uint16_t count;         /* particles, 8..FLUID_MAX (read at a refill) */
        int16_t tilt;           /* box angle, 1/1024 turn: 0 level, 256 = a quarter turn */
        int16_t kick;           /* 0, or a shake strength (Q6 pixels per step) */
        int16_t cx, cy;         /* box centre on screen, pixels */
        uint8_t iterations;     /* neighbour passes per step (2 or 3) */
        uint8_t substeps;       /* steps per frame (1 or 2) */
        uint16_t seed;          /* varies the shake */
} fluid_in;

typedef struct {
        int16_t x, y;           /* screen pixels, the particle's centre */
        uint16_t speed;         /* how fast it moves, 0..255 (for the highlight) */
} fluid_particle;

typedef struct {
        uint32_t magic;
        uint16_t count;
        uint16_t impacts;       /* how hard the water hit the walls this frame, 0..65535 */
        int16_t box[8];         /* the box's four corners on screen */
        fluid_particle p[FLUID_MAX];
} fluid_out;                    /* 24 + 128 * 6 = 792 bytes */

#endif
