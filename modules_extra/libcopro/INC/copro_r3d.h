/*
 * copro_r3d: draw 3D (and 2D) overlays with the R3D module on the CD-Block SH-1, from SH-2 code.
 *
 * The idea in one picture:
 *
 *     SH-2 (your game)                         CD-Block SH-1 (R3D module)
 *     ----------------                         --------------------------
 *     once:  meshes, textures, CLUTs,  --64--> kept in buffer partitions
 *            material table
 *     frame: build a frame record      --64--> read the frame record, transform, light, sort,
 *            (camera, meshes, spheres,          rasterize with inverse texture mapping,
 *             2D primitives)           --AB--> blend, write the image into the buffer
 *            ... run the game ...
 *            copro_r3d_poll()          <-61--  image sectors (RGB555 or 8-bit indices)
 *            show it as a VDP1 sprite or VDP2 bitmap on top of the game's picture
 *
 * Both SH-2s stay free while the SH-1 draws. There is no SH-2 version: without the SH-1 firmware
 * copro_init() and copro_r3d_init() return COPRO_E_NO_SH1.
 *
 * Typical frame loop:
 *
 *     copro_r3d_t r3d;                    // once
 *     copro_r3d_init(&r3d, r3d_package, r3d_package_bytes);
 *     copro_r3d_resident(&r3d, 20, mesh, mesh_bytes);       // and the textures, CLUTs, materials
 *
 *     r3d_frame_t f;                      // every frame
 *     r3d_frame_begin(&f, frame_sector, 128, 112, R3D_FORMAT_RGB555, 160, 64, 56, 16, 8);
 *     r3d_frame_materials(&f, 19, 0);
 *     r3d_frame_light(&f, 0, -2896, -2896, 800);
 *     r3d_frame_mesh(&f, 20, 0, 0, matrix);
 *     r3d_frame_end(&f);
 *     copro_r3d_begin(&r3d, frame_sector, image, sizeof image);
 *     ...game logic...
 *     if (copro_r3d_poll(&r3d) == COPRO_OK)  // the image is in `image`: copy it to VDP1 VRAM
 *
 * Partitions. The default set uses 22 (frame record), 23 (image) and 21 (module upload), and your
 * resident data goes in the others you claim, 16..20 in the examples. See copro.h on why high
 * numbers.
 */
#ifndef LIBCOPRO_R3D_HOST_H
#define LIBCOPRO_R3D_HOST_H

#include "copro.h"
#include "r3d.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct copro_r3d {
        copro_module_t module;
        uint8_t input;       /* partition (and filter) of the frame record */
        uint8_t output;      /* partition (and filter) the image is filed into */
        uint8_t scratch;     /* partition used while uploading the module */
        uint8_t state;       /* internal */
        uint8_t *image;      /* where the finished image goes */
        uint32_t image_bytes;
        uint16_t sectors;    /* image sectors of the current frame */
        uint32_t result;     /* the last job's result word, see r3d.h "Job result" */
} copro_r3d_t;

/* Sets up R3D. package/bytes: the module package (r3d-module.bin, CRC included). Uses the
 * default partitions (input 22, output 23, scratch 21); change r->input/output/scratch before the
 * first copro_r3d_begin() if those clash with your game. Call copro_init() first. On the SH-1 this
 * uploads the module, so call it while the CD-Block is not busy loading files. */
int copro_r3d_init(copro_r3d_t *r, const void *package, uint32_t bytes);

/* Puts resident data (a mesh, a texture, a CLUT set, a material table: anything a frame record
 * names by partition and position) into `partition`, replacing what it held. */
int copro_r3d_resident(copro_r3d_t *r, uint8_t partition, const void *data, uint32_t bytes);

/* Starts drawing the frame whose record is in `frame` (one 2048-byte sector, see r3d_frame_*).
 * The image (image_sectors x 2048 bytes, see copro_r3d_image_bytes()) arrives in `image`. Returns
 * at once; the SH-1 draws while your game runs. */
int copro_r3d_begin(copro_r3d_t *r, const void *frame, void *image, uint32_t image_bytes);

/* COPRO_BUSY while the SH-1 draws, COPRO_OK once the image is in `image` (r->result: bits 0..7
 * sectors, 8..23 primitives drawn, 24..31 warnings), or an error (r->result >> 24 = R3D_FAIL_*). */
int copro_r3d_poll(copro_r3d_t *r);

/* copro_r3d_poll() until it is not busy. */
int copro_r3d_wait(copro_r3d_t *r);

/* Image size for a frame: whole sectors of rows. */
uint32_t copro_r3d_image_bytes(uint16_t width, uint16_t height, uint8_t format);

/* ---- Building a frame record on the SH-2 ----
 * The record is one 2048-byte sector: a 32-byte header and then commands. These helpers write it
 * in the CD-Block's byte order whatever CPU runs them. Each returns 0, or -1 when the sector is
 * full (the command is not added). */
typedef struct {
        uint8_t *p;
        uint16_t used;
        uint16_t commands;
        uint8_t full;
} r3d_frame_t;

/* width x height pixels; format R3D_FORMAT_RGB555 or R3D_FORMAT_INDEX8. focal: projection
 * distance in pixels (screen x = cx + focal * x / z). near: nearest z drawn. zshift: depth sort
 * scale, bucket = (z0 + z1 + z2) >> zshift, 256 buckets (pick it so 3 x your far z >> zshift is
 * about 255). */
void r3d_frame_begin(r3d_frame_t *f, void *sector, uint16_t width, uint16_t height, uint8_t format,
                     int16_t focal, int16_t cx, int16_t cy, int16_t near_z, uint8_t zshift);
/* Clear to `color` instead of transparent. */
void r3d_frame_clear(r3d_frame_t *f, uint16_t color);
/* Wireframe: the SH-1 draws only the edges of every triangle (an octagon for a sphere), in
 * `color` (an RGB555 pixel with bit 15 set, or a palette index for INDEX8 images). */
void r3d_frame_wireframe(r3d_frame_t *f, uint16_t color);
int r3d_frame_materials(r3d_frame_t *f, uint8_t partition, uint16_t position);
/* light: view-space unit vector toward the light, Q12 (4096 = 1.0). ambient Q12. */
int r3d_frame_light(r3d_frame_t *f, int16_t lx, int16_t ly, int16_t lz, int16_t ambient);
/* m: 3x4 matrix, rows (m00 m01 m02 tx) (m10 m11 m12 ty) (m20 m21 m22 tz), rotation Q12,
 * translation in view units. */
int r3d_frame_mesh(r3d_frame_t *f, uint8_t partition, uint16_t position, uint8_t material_base,
                   const int16_t m[12]);

typedef struct {
        int16_t x, y, z;     /* centre, view space */
        int16_t radius;
        uint8_t material;
} r3d_sphere_t;
/* Adds spheres (splits into several commands when needed). */
int r3d_frame_spheres(r3d_frame_t *f, const r3d_sphere_t *s, uint16_t count);

typedef struct {
        struct {
                int16_t x, y;    /* screen pixels in Q4 (16 = one pixel) */
                uint8_t u, v;    /* texels */
                uint8_t shade;   /* 0 dark .. 255 bright */
        } corner[4];
        uint16_t depth;          /* sort key before >> zshift, about 3 x view z */
        uint8_t material;
        uint8_t corners;         /* 3 triangle, 4 quad */
} r3d_prim2d_t;
/* Adds screen-space triangles and quads (28 a command, split as needed). */
int r3d_frame_prims2d(r3d_frame_t *f, const r3d_prim2d_t *p, uint16_t count);

/* Writes the command count. Returns 0, or -1 if any command did not fit. */
int r3d_frame_end(r3d_frame_t *f);

/* Converts a 16.16 fixed-point 3x4 matrix (SGL's FIXED / SRL's Fxp, rows of rotation then
 * translation in the same layout as above) to R3D's: rotation >> 4 to Q12, translation >> 16. */
void r3d_matrix_from_fixed(const int32_t m16[12], int16_t out[12]);

#ifdef __cplusplus
}
#endif

#endif
