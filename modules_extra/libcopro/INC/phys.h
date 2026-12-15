/*
 * libcopro physics module: the messages between the SH-2 and the SH-1.
 *
 * Every frame the SH-2 puts one PHYS_IN record (one sector) into the input partition and starts a
 * job; the SH-1 steps the simulation and files one PHYS_OUT record (one sector) into the output
 * partition, with everything the SH-2 needs to draw: each ball's screen position and the four
 * screen corners of its rotated sprite. The balls themselves live on the SH-1 between frames.
 *
 * Both CPUs are big-endian SH processors compiled by the same GCC, so these structs have the
 * same layout on both sides: the SH-2 fills them in directly.
 *
 * Units: pixels in Q8 fixed point (256 = one pixel) unless noted; angles in 1/1024 of a turn.
 */
#ifndef LIBCOPRO_PHYS_H
#define LIBCOPRO_PHYS_H

#include <stdint.h>

#define PHYS_MAGIC_IN 0x50485931u   /* "PHY1" */
#define PHYS_MAGIC_OUT 0x50485952u  /* "PHYR" */
#define PHYS_MAX_BALLS 24

#define PHYS_STEP 0    /* advance the simulation one frame */
#define PHYS_RESET 1   /* replace the balls with the ones in this record, then step */

typedef struct {
        int16_t x, y;      /* start position in the box, pixels from its centre (whole pixels) */
        int16_t vx, vy;    /* start velocity, Q8 pixels per frame */
        uint16_t radius;   /* pixels */
        uint16_t pad;
} phys_ball_init;

typedef struct {
        uint32_t magic;          /* PHYS_MAGIC_IN */
        uint16_t command;        /* PHYS_STEP or PHYS_RESET */
        uint16_t count;          /* balls (PHYS_RESET) */
        int16_t box_w, box_h;    /* box inside size, whole pixels */
        int16_t cx, cy;          /* where the box centre is on screen, whole pixels */
        int16_t tilt;            /* box rotation on screen, 1/1024 turn, clockwise */
        int16_t gravity;         /* Q8 pixels per frame per frame, straight down the screen */
        int16_t kick_x, kick_y;  /* Q8 pixels per frame, added to every ball this frame (screen axes) */
        uint16_t restitution;    /* Q8: 256 = perfectly bouncy */
        uint16_t friction;       /* Q8 velocity lost per frame along a wall in contact */
        uint16_t substeps;       /* 1..8: more = steadier stacks */
        uint16_t kick_ball;      /* 0: the kick goes to every ball; n: only to ball n - 1 */
        phys_ball_init balls[PHYS_MAX_BALLS];
} phys_in;

typedef struct {
        int16_t x, y;            /* screen centre, whole pixels */
        int16_t corner[8];       /* sprite corners A B C D on screen: top-left, top-right,
                                    bottom-right, bottom-left of the ball's texture */
        uint16_t angle;          /* rolling angle + tilt, 1/1024 turn */
        uint16_t hit;            /* strongest impact this frame, Q8 pixels per frame (for sound) */
} phys_ball_out;

typedef struct {
        uint32_t magic;          /* PHYS_MAGIC_OUT */
        uint32_t frame;          /* frames simulated since the last reset */
        uint16_t count;
        uint16_t contacts;       /* ball-ball contacts this frame */
        int16_t box[8];          /* the box's four inside corners on screen */
        phys_ball_out balls[PHYS_MAX_BALLS];
        int16_t rim[8];          /* the open box's front edge on screen: the box corners 5/4 as far
                                    from the centre, as if 1/5 nearer the viewer. The SH-2 draws the
                                    side walls and floor between box[] and rim[]. */
} phys_out;

/* Job argument: input partition << 24 | output filter << 16. Result: contacts << 16 | balls. */

#endif
