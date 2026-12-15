#include "avr_internal.h"

static uint32_t avr_buffer_extent(int slen)
{
    return (uint32_t)(GEO_NUM_STREAMS * GEO_NUM_COMPS) * GEO_REGION_STRIDE(slen);
}

int avrCreateBuffer(AvrBuffer *buf, const AvrBufferDesc *desc)
{
    if (!g_avr.initialized || !buf || !desc || g_avr.nBuffers >= AVR_MAX_BUFFERS)
        return -1;

    int slen = 0;
    int total = 0;
    for (int i = 0; i < AVR_MAX_STREAMS; i++) {
        if (desc->nVerts[i] < 0)
            return -1;
        if (desc->nVerts[i] > slen)
            slen = desc->nVerts[i];
        total += desc->nVerts[i];
    }
    if (slen == 0 || !desc->outXyz[0] || !desc->outXyz[1] || !desc->outXyz[2])
        return -1;

    uint32_t extent = avr_buffer_extent(slen);
    if (g_avr.sramNextFree + extent > SRAM_ALLOC_LIMIT)
        return -1;

    *buf = (AvrBuffer){0};
    buf->nStreams = desc->nStreams;
    for (int i = 0; i < AVR_MAX_STREAMS; i++) {
        buf->nVerts[i] = desc->nVerts[i];
        buf->outOffset[i] = desc->outOffset[i];
    }
    for (int i = 0; i < 3; i++)
        buf->outXyz[i] = desc->outXyz[i];

    buf->slen = slen;
    buf->totalVerts = total;
    buf->sramOffset = g_avr.sramNextFree;
    g_avr.sramNextFree += extent;

    dsp_build_madrs(buf->baseMadrs, slen, buf->sramOffset);

    buf->active = 1;
    buf->uploaded = 0;
    g_avr.buffers[g_avr.nBuffers++] = buf;

    return 0;
}

void avrDestroyBuffer(AvrBuffer *buf)
{
    if (!buf || !buf->active)
        return;

    if (g_avr.activeBuf == buf)
        avrWait(buf);

    for (int i = 0; i < g_avr.nBuffers; i++) {
        if (g_avr.buffers[i] == buf) {
            g_avr.buffers[i] = g_avr.buffers[g_avr.nBuffers - 1];
            g_avr.nBuffers--;
            break;
        }
    }

    if (buf->sramOffset + avr_buffer_extent(buf->slen) == g_avr.sramNextFree)
        g_avr.sramNextFree = buf->sramOffset;

    buf->active = 0;
}

void avrUploadStream(AvrBuffer *buf, int stream, const vertex_aos_t *verts, int n)
{
    if (!buf || !buf->active || stream < 0 || stream >= AVR_MAX_STREAMS || n < 0 || (n > 0 && !verts))
        return;

    if (g_avr.activeBuf == buf)
        avrWait(buf);

    if (n > buf->nVerts[stream])
        n = buf->nVerts[stream];

    int slen = buf->slen;
    uint32_t offset = buf->sramOffset;

    for (int c = 0; c < GEO_NUM_COMPS; c++) {
        uint32_t base = input_region_base(MADRS_IN(stream, c), slen) + offset;

        for (int k = 0; k < n; k++) {
            int16_t val = (c == 0) ? verts[k].x : (c == 1) ? verts[k].y : verts[k].z;
            AVR_RING16(base + k) = (uint16_t)val;
        }
        for (int k = n; k < slen; k++)
            AVR_RING16(base + k) = 0;
    }

    buf->uploaded = 1;
}
