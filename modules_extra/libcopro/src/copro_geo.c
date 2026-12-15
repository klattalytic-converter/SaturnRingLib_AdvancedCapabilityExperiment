/* libcopro GEO, SH-2 side. See host/include/copro_geo.h. */
#include "copro_geo.h"

int copro_geo_init(copro_geo_t *g, const void *package, uint32_t bytes)
{
        int e;
        g->module.package = package;
        g->module.bytes = bytes;
        g->module.handle = 0;
        g->input = 22;
        g->output = 23;
        g->scratch = 21;
        g->busy = 0;
        g->result = 0;
        if (copro_backend() != COPRO_SH1)
                return COPRO_E_NO_SH1;
        if ((e = copro_claim(g->scratch)) || (e = copro_claim(g->input)) || (e = copro_claim(g->output)))
                return e;
        return copro_module_load(&g->module, g->scratch);
}

int copro_geo_resident(copro_geo_t *g, uint8_t partition, const void *data, uint32_t bytes)
{
        int e;
        (void)g;
        if (partition >= 24 || !bytes)
                return COPRO_E_ARGUMENT;
        if ((e = copro_claim(partition)) || (e = copro_delete(partition)))
                return e;
        return copro_put(partition, data, bytes);
}

int copro_geo_begin(copro_geo_t *g, const geo_frame *frame, void *dest)
{
        int e;
        if (g->busy || ((uintptr_t)dest & 3))
                return COPRO_E_ARGUMENT;
        g->dest = dest;
        g->sectors = (uint16_t)GEO_OUTPUT_SECTORS(frame->max_faces);
        if ((e = copro_delete(g->input)) || (e = copro_delete(g->output)) ||
            (e = copro_put(g->input, frame, sizeof *frame)))
                return e;
        e = copro_submit(&g->module, (uint32_t)g->input << 24 | (uint32_t)g->output << 16 |
                                     (uint32_t)(g->sectors + GEO_SCRATCH_SECTORS));
        if (e == COPRO_OK)
                g->busy = 1;
        return e;
}

int copro_geo_poll(copro_geo_t *g)
{
        int r;
        if (!g->busy)
                return COPRO_E_ARGUMENT;
        r = copro_poll(&g->result);
        if (!copro_job_ended(r))
                return r;
        g->busy = 0;
        if (r == COPRO_OK) {
                /* Only the sectors the drawn faces use: each one costs about 2 ms to fetch. */
                uint16_t used = (uint16_t)GEO_USED_SECTORS(GEO_RESULT_FACES(g->result));
                /* copro_get fills dest with 32-bit data-port reads, so dest must be 4-byte aligned. */
                r = copro_get(g->output, 0, used < g->sectors ? used : g->sectors, g->dest);
        }
        copro_delete(g->output);
        return r;
}
