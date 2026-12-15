/*
 * R3D core: the renderer itself, written once in portable C. The same source is built twice:
 * for the CD-Block's SH-1 as a module (r3d_module.c is the glue), and for a PC as the reference
 * the emulator tests compare against bit for bit.
 * The core never talks to hardware. It asks its glue for sectors with r3d_sector() and draws into
 * rows the glue hands it.
 */
#ifndef LIBCOPRO_R3D_CORE_H
#define LIBCOPRO_R3D_CORE_H

#include <stdint.h>
#include "r3d.h"

/* Scratch memory: one sector per block (CD-buffer sectors on the SH-1, plain RAM on the SH-2). */
#define R3D_VERTICES_PER_BLOCK 128
#define R3D_PRIMS_PER_BLOCK 192
#define R3D_VERTEX_BLOCKS (R3D_MAX_VERTICES / R3D_VERTICES_PER_BLOCK)
#define R3D_PRIM_BLOCKS ((R3D_MAX_PRIMS + R3D_PRIMS_PER_BLOCK - 1) / R3D_PRIMS_PER_BLOCK)
#define R3D_SCRATCH_BLOCKS (R3D_VERTEX_BLOCKS + R3D_PRIM_BLOCKS)   /* vertices first, then primitives */
#define R3D_SCRATCH_BYTES 2048

/* The glue provides this: the data of the sector at position in partition, or 0 if there is none
 * or it is a mode 2 form 2 sector. */
const uint8_t *r3d_sector(int partition, int position);

typedef struct {
        int16_t x, y;     /* screen position, Q4 (1/16 pixel) */
        int16_t z;        /* view z, or R3D_CLIPPED when the vertex can't be drawn */
        uint8_t u, v;     /* texture position from the mesh, texels */
        int16_t shade;    /* light, Q12: 0 dark .. 4096 full */
        int16_t nx, ny;   /* view-space normal x and y, Q12, for environment mapping */
} r3d_vertex;

#define R3D_CLIPPED (-32768)

typedef struct {
        uint16_t a, b, c; /* vertices, or for a sphere a = its index */
        uint8_t kind;     /* 0 triangle, 1 sphere */
        uint8_t material;
        uint16_t next;    /* next primitive in the same depth bucket, 0xffff none */
} r3d_prim;

typedef struct {
        int16_t x, y, r;  /* screen centre and radius, Q4 */
        int16_t z;
} r3d_sphere;

typedef struct {
        /* The frame. */
        uint16_t width, height;
        uint8_t format, bytes_per_pixel, zshift, flags;
        uint8_t rows_log2;          /* rows a sector holds, log 2 */
        uint16_t row_bytes;
        uint16_t clear;
        uint16_t wire;              /* edge colour in wireframe frames */
        int16_t focal, cx, cy, near_z;
        uint8_t *rows[R3D_MAX_HEIGHT];

        /* Commands still to run. */
        const uint8_t *command;
        uint16_t commands_left;
        uint16_t command_bytes_left;

        /* State the commands set. */
        int16_t light[3], ambient;
        const uint8_t *materials;

        /* A mesh command in progress: its stage, the next vertex or face, its vertices' base in
         * the vertex buffer, and its matrix and data. */
        uint8_t mesh_stage, mesh_partition, mesh_material_base;
        uint16_t mesh_next, mesh_count, mesh_base, mesh_position;
        uint16_t mesh_vertex_position, mesh_face_position, mesh_faces;
        int16_t m[12];

        /* What the commands produced. The vertex and primitive buffers are too big for the SH-1
         * module's 16 KB, so they live in scratch memory the glue provides: on the SH-1, four
         * CD-buffer sectors the job takes. R3D_SCRATCH_BLOCKS blocks of R3D_SCRATCH_BYTES. */
        r3d_vertex *vertex_block[R3D_VERTEX_BLOCKS];
        r3d_prim *prim_block[R3D_PRIM_BLOCKS];
        r3d_sphere spheres[R3D_MAX_SPHERES];
        uint16_t vertex_count, prim_count, sphere_count;
        uint16_t bucket[256];

        /* Rasterizing: the bucket and primitive next to draw. */
        int16_t raster_bucket;
        uint16_t raster_prim;

        /* The bound texture and CLUT, kept while the next material uses the same ones. */
        const uint8_t *tex_rows[1 << R3D_MAX_TEX_LOG2];
        uint32_t tex_key, clut_key;
        const uint8_t *clut_level[R3D_MAX_LEVELS + 2];
        uint8_t levels;

        uint16_t drawn;
        uint8_t warnings;
} r3d_ctx;


/* Reads the frame record and sets up the context. Returns 0, or R3D_FAIL_FRAME. */
int r3d_begin(r3d_ctx *c, const uint8_t *frame);

/* Hands the core its scratch blocks, each R3D_SCRATCH_BYTES, 4-byte aligned. */
void r3d_scratch(r3d_ctx *c, int block, void *memory);

/* The image's size in sectors, and the rows a sector holds. */
int r3d_sectors(const r3d_ctx *c);
int r3d_rows_per_sector(const r3d_ctx *c);

/* Points rows [y, y + count) at an image sector's data and clears them. */
void r3d_attach_rows(r3d_ctx *c, int y, int count, uint8_t *data);

/* Runs commands for one bounded step. Returns 1 when every command has run, 0 when there is more,
 * or a negative failure reason. */
int r3d_commands_step(r3d_ctx *c);

/* Draws up to budget primitives, farthest first. Returns 1 when everything is drawn, 0 if not. */
int r3d_raster_step(r3d_ctx *c, int budget);

/* The job result once done: (warnings << 24) | (drawn << 8) | sectors. */
uint32_t r3d_result(const r3d_ctx *c, int sectors);

#endif
