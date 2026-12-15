/*
 * Echo path tracing on the CD-Block SH-1: the records the SH-2 and the audio module trade.
 *
 * The world is a flat plan seen from above: walls are line segments in screen pixels. The SH-2
 * sends the walls, where the sound starts (the source) and where the player hears it (the
 * listener). The SH-1 fires rays from the source in a fan, bounces each one off the walls up to
 * `bounces` times, and every ray that passes the listener becomes an echo: how long its path was
 * (its delay), how loud it still is, and which side it arrived from. Rays that arrive at almost
 * the same time are merged into one echo. The SH-2 then only plays the sample once per echo, at
 * the delay, level and pan the SH-1 worked out.
 */
#ifndef LIBCOPRO_ECHO_H
#define LIBCOPRO_ECHO_H

#include <stdint.h>

#define ECHO_MAGIC_IN 0x45434831u   /* "ECH1" */
#define ECHO_MAGIC_OUT 0x45434852u  /* "ECHR" */

#define ECHO_MAX_WALLS 64
#define ECHO_MAX_RAYS 128
#define ECHO_MAX_BOUNCES 6
#define ECHO_MAX_TAPS 16
#define ECHO_DRAW_RAYS 32           /* rays whose paths come back for drawing */

typedef struct {
        int16_t x0, y0, x1, y1;     /* whole pixels */
} echo_wall;

typedef struct {
        uint32_t magic;             /* ECHO_MAGIC_IN */
        uint16_t walls;             /* 1..ECHO_MAX_WALLS */
        uint16_t rays;              /* 8..ECHO_MAX_RAYS, spread evenly round the source */
        uint16_t bounces;           /* 0..ECHO_MAX_BOUNCES wall reflections per ray */
        uint16_t absorb;            /* Q8 energy a wall keeps per bounce: 256 = a perfect mirror */
        int16_t src_x, src_y;       /* whole pixels */
        int16_t ear_x, ear_y;
        uint16_t ear_radius;        /* a ray closer than this to the listener is heard, pixels */
        uint16_t merge;             /* paths closer than this in length become one echo, pixels */
        echo_wall wall[ECHO_MAX_WALLS];
} echo_in;

typedef struct {
        uint16_t length;            /* path length, pixels: the delay is length x the scale */
        uint16_t gain;              /* Q8, 256 = the direct sound at 0 px */
        int16_t pan;                /* -256 arrives from the left .. 256 from the right */
        uint16_t bounces;           /* reflections on the way (of the loudest path merged in) */
} echo_tap;

typedef struct {
        uint8_t points;             /* 2..ECHO_MAX_BOUNCES + 2 */
        uint8_t heard;              /* 1: this ray reached the listener */
        int16_t xy[2 * (ECHO_MAX_BOUNCES + 2)];
} echo_path;

typedef struct {
        uint32_t magic;             /* ECHO_MAGIC_OUT */
        uint16_t taps;              /* echoes found, loudest kept, sorted by length */
        uint16_t heard;             /* rays that reached the listener */
        echo_tap tap[ECHO_MAX_TAPS];
        echo_path path[ECHO_DRAW_RAYS];
} echo_out;

/* Job argument: input partition << 24 | output filter << 16. Result: heard << 16 | taps. */

#endif
