/*
 * libcopro GEO on the SH-2 side: the SH-1 transforms, lights, culls and sorts your meshes and
 * hands back finished VDP1 commands. See sh1/geo/geo.h for the record and mesh formats.
 *
 *   copro_geo_init()       loads the module onto the SH-1
 *   copro_geo_resident()   puts meshes up once (tools/geo.py builds them)
 *   each frame             fill a geo_frame, copro_geo_begin(frame, where-in-VRAM),
 *                          copro_geo_poll() until COPRO_OK, then put one VDP1 "skip-call" command
 *                          that targets frame.vram_base in your own command list
 *
 * Keep two VRAM areas and alternate them: VDP1 may still be drawing last frame's commands while
 * the next ones arrive. All the work happens on the SH-1; the SH-2 only sends the record and
 * copies the answer. Without the SH-1 firmware, copro_geo_init() returns COPRO_E_NO_SH1.
 */
#ifndef LIBCOPRO_COPRO_GEO_H
#define LIBCOPRO_COPRO_GEO_H

#include "copro.h"
#include "geo.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct copro_geo {
        copro_module_t module;
        uint8_t input, output, scratch;  /* partitions: default 22, 23, 21 */
        uint8_t busy;
        uint8_t *dest;
        uint16_t sectors;
        uint32_t result;                 /* GEO_RESULT_* of the last job, or reason << 24 if failed */
} copro_geo_t;

int copro_geo_init(copro_geo_t *g, const void *package, uint32_t bytes);
int copro_geo_resident(copro_geo_t *g, uint8_t partition, const void *data, uint32_t bytes);
/* dest: CPU address where the output goes, normally VDP1 VRAM (0x25C00000) + frame->vram_base. */
int copro_geo_begin(copro_geo_t *g, const geo_frame *frame, void *dest);
int copro_geo_poll(copro_geo_t *g);

#ifdef __cplusplus
}
#endif
#endif
