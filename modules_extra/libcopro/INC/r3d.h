/*
 * libcopro R3D: a small 3D renderer that runs on the CD-Block's SH-1 and returns a finished
 * overlay image to the SH-2, which shows it on top of the game's own picture (a VDP1 sprite or a
 * VDP2 bitmap). Both SH-2s stay free.
 *
 * This header is the data format shared by the SH-1 module, the SH-2 library and the tools. Every
 * multi-byte field is big-endian, the native order of the SH-1 and SH-2, so the SH-2 can build
 * these records with plain C structs.
 *
 * Where the data lives. The SH-2 puts data into CD-Block buffer partitions with command 64:
 *   - Resident data (meshes, material tables, textures, CLUTs) once, into partitions it keeps.
 *   - One frame record per frame into the job's input partition.
 * A job's argument names the input partition and the output filter. The frame record names the
 * resident partitions. The job files the overlay image into the output filter's partition, one
 * sector per band of rows, top band first. The SH-2 gets them with 61 and deletes them with 62.
 *
 * A "location" is a partition number and a sector position within that partition. Records never
 * straddle a sector boundary: sizes and strides below are chosen so they don't.
 */
#ifndef LIBCOPRO_R3D_H
#define LIBCOPRO_R3D_H

#define R3D_SECTOR_BYTES 2048

/* ---- Frame record: input partition, position 0. One sector. ---- */
#define R3D_FRAME_MAGIC 0x52334431u  /* "R3D1" */

#define R3D_FORMAT_RGB555 0  /* 16 bpp, VDP1 RGB: bit 15 set on drawn pixels, 0x0000 transparent */
#define R3D_FORMAT_INDEX8 1  /* 8 bpp palette index, 0 transparent (VDP1 8 bpp sprite) */

#define R3D_FRAME_CLEAR_COLOR 0x01  /* clear to clear_color instead of 0 (transparent) */
#define R3D_FRAME_WIREFRAME 0x02    /* draw only each primitive's edges, in the wire colour */

/* Frame header, 32 bytes, then commands. */
#define R3D_FH_MAGIC 0         /* u32 */
#define R3D_FH_WIDTH 4         /* u16, row bytes (width * bpp / 8) must divide 2048 */
#define R3D_FH_HEIGHT 6        /* u16, 1..R3D_MAX_HEIGHT */
#define R3D_FH_FORMAT 8        /* u8 */
#define R3D_FH_FLAGS 9         /* u8 */
#define R3D_FH_CLEAR 10        /* u16 */
#define R3D_FH_FOCAL 12        /* s16, projection focal length in pixels */
#define R3D_FH_CX 14           /* s16, projection centre x in pixels */
#define R3D_FH_CY 16           /* s16, projection centre y in pixels */
#define R3D_FH_NEAR 18         /* s16, nearest view z drawn; triangles with a vertex nearer are dropped */
#define R3D_FH_ZSHIFT 20       /* u8, depth bucket = (z0 + z1 + z2) >> zshift, 256 buckets */
#define R3D_FH_COMMANDS 22     /* u16, command count */
#define R3D_FH_WIRE 24         /* u16, edge colour for R3D_FRAME_WIREFRAME */
#define R3D_FH_BYTES 32

/* Commands. Each starts with u8 op, u8 size in 4-byte words (header included), so a command is at
 * most 1020 bytes. */
#define R3D_OP_MATERIALS 1  /* bind the material table */
#define R3D_OP_MESH 2       /* draw a resident mesh (triangles and quads) with a matrix */
#define R3D_OP_PRIMS2D 3    /* draw screen-space triangles and quads carried in the command */
#define R3D_OP_LIGHT 4      /* set the view-space light and ambient level */
#define R3D_OP_SPHERES 5    /* draw true spheres, shaded and mapped per pixel */

/* R3D_OP_MATERIALS, 8 bytes: +2 u8 partition, +4 u16 position. */
#define R3D_MATERIALS_BYTES 8

/* R3D_OP_LIGHT, 12 bytes: +4 s16 light[3], a view-space unit vector toward the light, Q12;
 * +10 s16 ambient, Q12 (0..4096). The default is light (0, 0, -4096), toward the viewer, ambient 0. */
#define R3D_LIGHT_BYTES 12

/* R3D_OP_MESH, 32 bytes:
 *   +2  u8 partition, +3 u8 material base (added to each face's material index)
 *   +4  s16 m[12]: rows (m00 m01 m02 tx) (m10 m11 m12 ty) (m20 m21 m22 tz), rotation in Q12,
 *       translation in view units. View space: x right, y down, z forward (into the screen).
 *   +28 u16 position of the mesh header sector in the partition, +30 u16 0 */
#define R3D_MESH_BYTES 32

/* R3D_OP_PRIMS2D: +2 u16 count, then count primitives of 36 bytes:
 *   4 x { s16 x, s16 y (pixels in Q4: 16 = one pixel), u8 u, u8 v (texels), u8 shade (0..255 = dark
 *   to bright), u8 0 }, then u16 depth (the bucket key before >> zshift: about 3 x view z),
 *   u8 material, u8 corners (3 triangle, 4 quad).
 * A command is at most 1020 bytes, so 28 primitives; use several commands for more. */
#define R3D_PRIM2D_BYTES 36

/* R3D_OP_SPHERES: +2 u16 count, then count spheres of 12 bytes:
 *   s16 x, y, z (view space), s16 radius (view units), u8 material, u8 0, u16 0.
 * Every pixel inside the sphere's outline gets its own normal, worked out from where the pixel
 * lies (inverse mapping), so the light and an environment map are exact per pixel: no facets.
 * Modes: FLAT, GOURAUD (per-pixel light), and the TEXTURE modes with ENVMAP. */
#define R3D_SPHERE_BYTES 12

/* ---- Mesh: header sector, then vertex sectors, then face sectors. ---- */
#define R3D_MESH_MAGIC 0x5233444Du  /* "R3DM" */
#define R3D_MH_MAGIC 0          /* u32 */
#define R3D_MH_VERTICES 4       /* u16 */
#define R3D_MH_FACES 6          /* u16 */
#define R3D_MH_VERTEX_POS 8     /* u16, first vertex sector, relative to the header's */
#define R3D_MH_FACE_POS 10      /* u16, first face sector, relative to the header's */

/* Vertex, 16 bytes, 128 a sector: s16 x, y, z (model units), s16 nx, ny, nz (unit normal Q12),
 * u8 u, u8 v (texels), u16 0. */
#define R3D_VERTEX_BYTES 16
/* Face, 12 bytes, 170 a sector (the last 8 bytes of each sector unused): u16 a, b, c, d (vertex
 * indices, clockwise on screen when facing the viewer; d = 0xffff for a triangle), u8 material,
 * u8 0, u16 0. A quad is drawn as triangles (a b c) and (a c d), both with the quad's depth. */
#define R3D_FACE_BYTES 12
#define R3D_FACES_PER_SECTOR 170

/* ---- Material table: one sector of 64 materials, 32 bytes each. ---- */
#define R3D_MATERIAL_BYTES 32
#define R3D_MATERIALS_PER_TABLE 64

#define R3D_MODE_FLAT 0            /* colour as is */
#define R3D_MODE_GOURAUD 1         /* clut[level][colour index], level from per-vertex light */
#define R3D_MODE_TEXTURE 2         /* clut[fixed level][texel] */
#define R3D_MODE_TEXTURE_SHADED 3  /* clut[level][texel], level from per-vertex light */
#define R3D_MODE_MASK 3
#define R3D_MODE_ENVMAP 0x04       /* u, v from the view-space normal (sphere map), not the vertex */
#define R3D_MODE_DOUBLE_SIDED 0x08 /* no back-face cull */
#define R3D_MODE_TEXEL0_OPAQUE 0x10 /* texel 0 is drawn; by default it is transparent */

#define R3D_BLEND_OPAQUE 0
#define R3D_BLEND_HALF 1   /* RGB555 only: (src + dst) / 2 over drawn pixels; src alone over transparent */
#define R3D_BLEND_ADD 2    /* RGB555 only: per-channel saturating add over drawn pixels */

/* Material fields. */
#define R3D_MT_MODE 0         /* u8 */
#define R3D_MT_BLEND 1        /* u8 */
#define R3D_MT_TEX_PART 2     /* u8 texture partition */
#define R3D_MT_TEX_LOG2W 3    /* u8, width = 1 << n, n 0..7 */
#define R3D_MT_TEX_LOG2H 4    /* u8, height = 1 << n, n 0..7 */
#define R3D_MT_CLUT_PART 5    /* u8 CLUT partition */
#define R3D_MT_TEX_POS 6      /* u16 first texture sector */
#define R3D_MT_CLUT_POS 8     /* u16 first CLUT sector */
#define R3D_MT_COLOR 10       /* u16: FLAT the pixel value, GOURAUD the colour index into the CLUT */
#define R3D_MT_LEVELS_LOG2 12 /* u8, shade levels = 1 << n, n 0..5 */
#define R3D_MT_FIXED_LEVEL 13 /* u8, the level R3D_MODE_TEXTURE uses */

/* Textures: 8 bpp texel indices, row-major, rows packed into sectors (a row never straddles).
 * CLUT: levels x 256 entries, level-major; RGB555 entries are u16 (4 levels a sector), INDEX8
 * entries are u8 (8 levels a sector). Level 0 is the darkest. */

/* ---- Limits of the SH-1 build (the module slot is 16 KB, code and data). ---- */
#define R3D_MAX_VERTICES 512   /* transformed vertices per frame */
#define R3D_MAX_PRIMS 768      /* visible triangles and spheres per frame, after culling */
#define R3D_MAX_SPHERES 32
#define R3D_MAX_HEIGHT 256
#define R3D_MAX_TEX_LOG2 7     /* textures up to 128 x 128 */
#define R3D_MAX_LEVELS 32
#define R3D_GUARD 511          /* screen coordinates beyond +-511 px drop the primitive */

/* ---- Job result. ----
 * Done: bits 0..7 sectors filed, bits 8..23 primitives drawn (saturating), bits 24..31 warnings.
 * Failed: reason << 24 | sectors filed (the module gives back every slot it took on failure, so
 * this is always 0). */
#define R3D_WARN_VERTICES 0x01   /* more vertices than R3D_MAX_VERTICES: the rest dropped */
#define R3D_WARN_PRIMS 0x02      /* more visible primitives than R3D_MAX_PRIMS: the rest dropped */
#define R3D_WARN_GUARD 0x04      /* a triangle beyond the guard band or nearer than near was dropped */
#define R3D_WARN_COMMAND 0x08    /* an unknown command was skipped */
#define R3D_WARN_DATA 0x10       /* a material, texture or CLUT was missing: its primitives skipped */

#define R3D_FAIL_ARGUMENT 7   /* argument out of range */
#define R3D_FAIL_NO_INPUT 1   /* no frame record */
#define R3D_FAIL_LIMIT 4      /* the image needs more sectors than the job's limit */
#define R3D_FAIL_NO_SLOT 5    /* no free buffer slot for the image */
#define R3D_FAIL_FORM2 6      /* the frame record is a mode 2 form 2 sector */
#define R3D_FAIL_FRAME 8      /* bad frame header: magic, size or format */
#define R3D_FAIL_DATA 9       /* a resident sector the frame names is missing or malformed */

#endif
