/*
 * libcopro GEO: a geometry engine on the CD-Block's SH-1 that writes VDP1 command lists.
 *
 * The SH-1 does the 3D maths a Saturn game normally spends SH-2 time on: it turns and projects
 * every vertex, lights it with coloured lights, drops faces that face away, sorts the rest far to
 * near, and writes the result as finished VDP1 commands (32 bytes each) and Gouraud tables. The
 * SH-2 copies those bytes from the CD-Block straight into VDP1 VRAM and calls them from its own
 * command list: one "call" command, whatever the number of polygons.
 *
 * This header is shared by the SH-1 module, the SH-2 library (host/include/copro_geo.h) and the
 * tools. Both CPUs are big-endian SH processors compiled by the same GCC, so the structs have the
 * same layout on both and the SH-2 fills them directly.
 *
 * Data:
 *   resident  meshes (tools/geo.py makes them) in partitions the game keeps
 *   per frame one geo_frame record (one sector) in the job's input partition
 *   result    the output partition gets GEO bytes laid out as:
 *               bytes 0..31        command 0: skip-jump to the first sorted face (or to command 1)
 *               bytes 32..63       command 1: skip-return, the end of the sub-list
 *               then groups of 160 bytes, one group per four drawn faces:
 *                 4 x 32 bytes     the four faces' VDP1 commands
 *                 32 bytes         their four 8-byte Gouraud tables
 *             VDP1 follows the links from command to command, so it never reads a Gouraud block
 *             as a command. Keeping each face's command and Gouraud table together means a frame
 *             with few faces uses only the first GEO_USED_BYTES(faces) bytes: the SH-2 fetches
 *             just those sectors (a CD-Block sector costs about 2 ms to fetch).
 *             The SH-2 copies the sectors to VDP1 VRAM at frame.vram_base and puts a
 *             "skip-call vram_base" command in its list. Every link and Gouraud address in the
 *             output already points into that VRAM area.
 */
#ifndef LIBCOPRO_GEO_H
#define LIBCOPRO_GEO_H

#include <stdint.h>

#define GEO_FRAME_MAGIC 0x47454F31u  /* "GEO1" */
#define GEO_MESH_MAGIC 0x47454F4Du   /* "GEOM" */
#ifndef GEO_MAX_OBJECTS                 /* a module short of memory may lower these two */
#define GEO_MAX_OBJECTS 16
#endif
#ifndef GEO_MAX_LIGHTS
#define GEO_MAX_LIGHTS 4
#endif
#define GEO_MAX_VERTICES 1024        /* per frame, all objects together */
#ifndef GEO_MAX_FACES
#define GEO_MAX_FACES 600            /* drawn faces per frame (a module may build with fewer) */
#endif

#define GEO_LIGHTING 0x0001          /* frame flag: light vertices, Gouraud-shade faces */
#define GEO_WIREFRAME 0x0002         /* frame flag: draw every kept face as an outline in wire_colour (VDP1
                                        polyline) instead of its texture or colour; no lighting is done */
#define GEO_OBJECT_UNLIT 0x01        /* object flag: skip lighting (faces drawn at full colour) */
#define GEO_OBJECT_VERTEX_COLOUR 0x02 /* object flag: no lighting; each vertex's pad[0] is its own
                                        Gouraud value (RGB555, 16 per channel = unchanged) */

/* A point light in view space. Colour Q8: 256 = the texture's own brightness. */
typedef struct {
        int16_t x, y, z;
        int16_t radius;                 /* no light at or beyond this distance */
        int16_t r, g, b;
        int16_t pad;
} geo_light;

typedef struct {
        uint8_t partition;              /* where the mesh is */
        uint8_t flags;                  /* GEO_OBJECT_UNLIT, or 0 */
        uint16_t position;              /* the mesh header's sector */
        int16_t m[12];                  /* object to view: rows (m00 m01 m02 tx) ..., rotation Q12 */
} geo_object;

typedef struct {
        uint32_t magic;                 /* GEO_FRAME_MAGIC */
        uint16_t objects;
        uint16_t max_faces;             /* sets the output size; at most GEO_MAX_FACES */
        int16_t focal, cx, cy, near_z;  /* screen x = cx + focal * x / z */
        uint32_t vram_base;             /* VDP1 VRAM byte offset where output byte 0 will be */
        uint32_t tex_base;              /* VDP1 VRAM byte offset of the mesh textures */
        uint8_t zshift;                 /* sort bucket = (za + zb + zc + zd) >> zshift, 0..255 */
        uint8_t lights;                 /* point lights used */
        uint16_t flags;                 /* GEO_LIGHTING */
        int16_t ambient[3];             /* Q8 */
        int16_t dir[3];                 /* view-space unit vector towards a directional light, Q12 */
        int16_t dir_colour[3];          /* Q8 */
        uint16_t wire_colour;           /* GEO_WIREFRAME: the outline colour, RGB555 with bit 15 set */
        geo_light light[GEO_MAX_LIGHTS];
        geo_object object[GEO_MAX_OBJECTS];
} geo_frame;

/* Mesh: header sector, vertex sectors, face sectors.
 * Header: u32 magic, u16 vertices, u16 faces, u16 first vertex sector, u16 first face sector
 * (both relative to the header). */
typedef struct {
        int16_t x, y, z;                /* model units */
        int16_t nx, ny, nz;             /* unit normal, Q12 */
        int16_t pad[2];
} geo_vertex;                           /* 16 bytes, 128 a sector */

typedef struct {
        uint16_t a, b, c, d;            /* vertices, clockwise on screen when facing the viewer;
                                           for a triangle d = c */
        uint16_t ctrl;                  /* VDP1 CMDCTRL: 2 distorted sprite, 4 polygon, + flip bits;
                                           bit 15 (GEO_DOUBLE_SIDED): don't cull */
        uint16_t pmod;                  /* VDP1 CMDPMOD without the Gouraud bit */
        uint16_t colr_or_srca;          /* polygon: CMDCOLR; sprite: texture offset / 8 from tex_base */
        uint16_t size;                  /* sprite: CMDSIZE */
} geo_face;                             /* 16 bytes, 128 a sector */

#define GEO_DOUBLE_SIDED 0x8000

#define GEO_COMMAND_BYTES 32
/* Where drawn face j's command and Gouraud table are, and how many bytes `faces` faces use. */
#define GEO_FACE_OFFSET(j) (64u + ((uint32_t)(j) >> 2) * 160u + ((uint32_t)(j) & 3u) * 32u)
#define GEO_GOURAUD_AT(j) (64u + ((uint32_t)(j) >> 2) * 160u + 128u + ((uint32_t)(j) & 3u) * 8u)
#define GEO_USED_BYTES(faces) (64u + (((uint32_t)(faces) + 3u) >> 2) * 160u)
#define GEO_USED_SECTORS(faces) ((GEO_USED_BYTES(faces) + 2047u) / 2048u)
#define GEO_OUTPUT_BYTES(max_faces) GEO_USED_BYTES(max_faces)
#define GEO_OUTPUT_SECTORS(max_faces) GEO_USED_SECTORS(max_faces)
#define GEO_SCRATCH_SECTORS (GEO_MAX_VERTICES * 8 / 2048)     /* transformed vertices */

/* Job argument: input partition << 24 | output filter << 16 | most sectors the job may file.
 * Result: faces drawn | vertices << 16 (saturated to 0x7FFF) | warnings << 31... see below. */
#define GEO_RESULT_FACES(r) ((r) & 0xFFFFu)
#define GEO_RESULT_VERTICES(r) (((r) >> 16) & 0x7FFFu)
#define GEO_RESULT_DROPPED 0x80000000u  /* some faces or vertices didn't fit the limits */

#define GEO_FAIL_ARGUMENT 1
#define GEO_FAIL_NO_INPUT 2
#define GEO_FAIL_FRAME 3
#define GEO_FAIL_NO_SLOT 4
#define GEO_FAIL_LIMIT 5
#define GEO_FAIL_DATA 6

#endif
