// libavr engine 2: no 68K, no timers. The DSP program (avr_geo2.c) takes the vertex index from a counter word in
// sound RAM, so the SH-2 starts a batch with one write and sees it end by reading that word. Sound RAM use is one
// 128 KB window (RBP .. RBP + 64K words); everything else, and the 68K, belong to whatever sound driver is present.
#include "avr_hw.h"
#include "avr_geo2.h"
#include "libavr/avr.h"

#ifndef AVR_WINDOW_BASE
#define AVR_WINDOW_BASE 0x5E000u    // byte offset in sound RAM, a multiple of 0x2000 (RBP counts 4K-word units); top of the 0x7F000 sample area
#endif
_Static_assert((AVR_WINDOW_BASE & 0x1FFF) == 0 && AVR_WINDOW_BASE + 0x20000u <= SCSP_RAM_SIZE, "AVR_WINDOW_BASE");

uint32_t avrWindowBase(void)
{
    return AVR_WINDOW_BASE;
}

#define WIN_WORD_BASE   (AVR_WINDOW_BASE / 2)
#define WIN16(word)     (((volatile uint16_t *)SCSP_RAM_BASE)[WIN_WORD_BASE + (word)])
#define WIN_RBC         ((uint16_t)(WIN_WORD_BASE >> 12))      // RBL 0: only TABLE addresses are used

// Window map, in words: constant, counter, then the idle scratch word and the buffers.
#define WIN_CONST       0x010
#define WIN_COUNTER     0x011
#define WIN_IDLE_MADRS  0x1000      // idle MADRS + index 2047 lands at 0x17FF, inside the scratch area
#define WIN_DATA_START  0x1800
#define WIN_WORDS       0x10000

#define AVR2_MIN_VERTS     16       // a batch must outlast the start check (about 2 samples)
#define AVR2_START_TRIES   8
#define AVR2_START_DELAY   300
#define AVR2_TIMEOUT       20000

typedef struct {
    int initialized;
    uint32_t nextFree;
    AvrBuffer *buffers[AVR_MAX_BUFFERS];
    int nBuffers;
    AvrBuffer *activeBuf;
    int retries;
} Avr2State;

static Avr2State g_avr;

static int buffer_verts(const AvrBuffer *buf)
{
    return buf->slen < AVR2_MIN_VERTS ? AVR2_MIN_VERTS : buf->slen;
}

static uint32_t buffer_extent(int slen)
{
    int n = slen < AVR2_MIN_VERTS ? AVR2_MIN_VERTS : slen;
    return (uint32_t)(2 * GEO_NUM_STREAMS * GEO_NUM_COMPS) * (uint32_t)(n + 1);
}

// Region index 0..14 are inputs, 15..29 outputs; each takes n + 1 words, the last one is the pad.
static uint16_t region_word(const AvrBuffer *buf, int idx)
{
    return (uint16_t)(buf->sramOffset + (uint32_t)idx * (uint32_t)(buffer_verts(buf) + 1));
}

static void spin(int n)
{
    for (volatile int d = 0; d < n; d++)
        ;
}

static void write_idle_madrs(void)
{
    volatile uint16_t *madrs = (volatile uint16_t *)SCSP_DSP_MADRS_BASE;

    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs[i] = WIN_IDLE_MADRS;
    madrs[GEO2_MADRS_CONST(GEO2_MAX_STREAMS)] = WIN_CONST;
    madrs[GEO2_MADRS_COUNTER(GEO2_MAX_STREAMS)] = WIN_COUNTER;
}

int avrDspConfigure(const AvrDspConfig *cfg)
{
    (void)cfg;
    return AVR_DSP_ERR_ENGINE;
}

int avrDspSetUserCoef(int index, int16_t value)
{
    (void)index; (void)value;
    return -1;
}

void avrRepairVectors(void)
{
}

int avrStartRetries(void)
{
    return g_avr.retries;
}

int avrInit(void)
{
    uint64_t mpro[DSP_TOTAL_STEPS];
    int16_t coef[DSP_COEF_COUNT];

    if (g_avr.initialized)
        avrShutdown();
    g_avr = (Avr2State){0};
    g_avr.nextFree = WIN_DATA_START;

    // MEM4MB must be set before any sound RAM access; a running sound driver has set it already. Other MVOL bits stay.
    AVR_REG16(SCSP_MVOL) |= SCSP_MVOL_MEM4MB;

    // Stop the old program, then bring up tables, window and RBC before the new program runs.
    dsp_clear_mpro();
    AVR_REG16(SCSP_RBC) = WIN_RBC;

    WIN16(WIN_COUNTER) = 0x7FFF;
    WIN16(WIN_CONST) = GEO_CONST_W;

    for (int i = 0; i < DSP_COEF_COUNT; i++)
        coef[i] = 0;
    dsp_geo2_coef(coef, GEO2_MAX_STREAMS);
    dsp_write_coef_table(coef);
    write_idle_madrs();

    dsp_geo2_build(mpro, 0, GEO2_MAX_STREAMS);
    for (int i = GEO2_STEPS(GEO2_MAX_STREAMS); i < DSP_TOTAL_STEPS; i++)
        mpro[i] = DSP_NOP;
    dsp_write_mpro(mpro);

    g_avr.initialized = 1;
    return 0;
}

void avrShutdown(void)
{
    avrReset();
    if (g_avr.initialized) {
        WIN16(WIN_COUNTER) = 0x7FFF;
        write_idle_madrs();
    }
    g_avr = (Avr2State){0};
}

void avrReset(void)
{
    if (g_avr.activeBuf)
        avrWait(g_avr.activeBuf);

    for (int i = 0; i < g_avr.nBuffers; i++)
        g_avr.buffers[i]->active = 0;

    g_avr.nBuffers = 0;
    g_avr.nextFree = WIN_DATA_START;
    g_avr.activeBuf = 0;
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
    if (slen == 0 || slen > GEO2_MAX_VERTS || !desc->outXyz[0] || !desc->outXyz[1] || !desc->outXyz[2])
        return -1;

    uint32_t extent = buffer_extent(slen);
    if (g_avr.nextFree + extent > WIN_WORDS)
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
    buf->sramOffset = g_avr.nextFree;
    g_avr.nextFree += extent;
    buf->active = 1;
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

    if (buf->sramOffset + buffer_extent(buf->slen) == g_avr.nextFree)
        g_avr.nextFree = buf->sramOffset;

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

    int nv = buffer_verts(buf);

    for (int c = 0; c < GEO_NUM_COMPS; c++) {
        uint32_t base = region_word(buf, stream * GEO_NUM_COMPS + c);

        for (int k = 0; k < n; k++) {
            int16_t val = (c == 0) ? verts[k].x : (c == 1) ? verts[k].y : verts[k].z;
            WIN16(base + k) = (uint16_t)val;
        }
        for (int k = n; k <= nv; k++)
            WIN16(base + k) = 0;
    }

    buf->uploaded = 1;
}

static void write_batch_madrs(const AvrBuffer *buf)
{
    uint16_t in[GEO2_MAX_STREAMS][GEO_NUM_COMPS];
    uint16_t out[GEO2_MAX_STREAMS][GEO_NUM_COMPS];
    uint16_t madrs[DSP_MADRS_COUNT];
    volatile uint16_t *madrs_reg = (volatile uint16_t *)SCSP_DSP_MADRS_BASE;

    for (int s = 0; s < GEO2_MAX_STREAMS; s++)
        for (int c = 0; c < GEO_NUM_COMPS; c++) {
            in[s][c] = region_word(buf, s * GEO_NUM_COMPS + c);
            out[s][c] = region_word(buf, GEO_NUM_STREAMS * GEO_NUM_COMPS + s * GEO_NUM_COMPS + c);
        }
    dsp_geo2_madrs(madrs, GEO2_MAX_STREAMS, buffer_verts(buf), in, out, WIN_CONST, WIN_COUNTER);

    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs_reg[i] = madrs[i];
}

int avrBegin(AvrBuffer *buf, const int16_t *const matrices[AVR_MAX_STREAMS])
{
    if (!g_avr.initialized || !buf || !buf->active || !buf->uploaded || !matrices || !matrices[0])
        return -1;

    if (g_avr.activeBuf && avrWait(g_avr.activeBuf) != 0)
        return -1;

    // The DSP is parked here (counter at the park index), so COEF and MADRS can change without a race.
    for (int s = 0; s < GEO_NUM_STREAMS; s++) {
        const int16_t *mat = matrices[0];
        if (s < buf->nStreams && matrices[s])
            mat = matrices[s];
        dsp_write_coef(s, mat);
    }
    write_batch_madrs(buf);

    // One write starts the batch. If it lands between the DSP's read and write of the counter in the same sample, the
    // DSP writes the parked value back, so the write is repeated until the counter is seen moving. A repeat while the
    // batch runs only restarts it.
    uint16_t start = GEO2_START_WORD(buffer_verts(buf));
    for (int attempt = 0; attempt < AVR2_START_TRIES; attempt++) {
        g_avr.retries += attempt > 0;
        uint32_t sr = avr_irq_disable();
        WIN16(WIN_COUNTER) = start;
        spin(AVR2_START_DELAY);
        uint16_t seen = WIN16(WIN_COUNTER);
        avr_irq_restore(sr);

        if (!GEO2_DONE(seen)) {
            g_avr.activeBuf = buf;
            return 0;
        }
    }

    WIN16(WIN_COUNTER) = 0x7FFF;
    write_idle_madrs();
    return -1;
}

int avrBeginUniform(AvrBuffer *buf, const int16_t *matrix)
{
    const int16_t *matrices[AVR_MAX_STREAMS] = { matrix, matrix, matrix, matrix, matrix };
    return avrBegin(buf, matrices);
}

// 15 entries (180 bytes) in the SCU indirect table; the 256-byte alignment is the size rounded up.
static avr_dma_entry_t g_dma_table[GEO_NUM_STREAMS * GEO_NUM_COMPS] __attribute__((aligned(256)));

static int dma_allowed(uint32_t dst, uint32_t src, uint32_t bytes)
{
#ifdef AVR_NO_DMA
    (void)dst; (void)src; (void)bytes;
    return 0;
#else
    // SCU DMA cannot reach LWRAM, and counts in 32-bit units here.
    return ((dst & 0x0F000000u) == 0x06000000u) && ((dst | src | bytes) & 3) == 0;
#endif
}

// A write to 0x40000000 | addr purges the 16-byte line at addr; used instead of CCR so SGL's cache mode stays intact.
static void purge_cache_lines(uint32_t addr, uint32_t bytes)
{
    uint32_t end = addr + bytes;

    for (uint32_t line = addr & ~(SH2_CACHE_LINE - 1); line < end; line += SH2_CACHE_LINE)
        AVR_REG32(SH2_CACHE_PURGE_AREA | (line & 0x1FFFFFFFu)) = 0;
}

int avrWait(AvrBuffer *buf)
{
    if (!buf || buf != g_avr.activeBuf)
        return -1;

    int done = 0;
    for (int i = 0; i < AVR2_TIMEOUT && !done; i++) {
        done = GEO2_DONE(WIN16(WIN_COUNTER));
        if (!done)
            spin(200);
    }
    if (!done) {
        WIN16(WIN_COUNTER) = 0x7FFF;
        g_avr.activeBuf = 0;
        return -1;
    }

    // The SCU reads the table from memory, so write it through the cache-through alias.
    volatile avr_dma_entry_t *tbl = (volatile avr_dma_entry_t *)(SH2_UNCACHED | (uintptr_t)g_dma_table);
    int n_dma = 0;

    for (int s = 0; s < GEO_NUM_STREAMS; s++) {
        int nv = buf->nVerts[s];
        if (nv <= 0)
            continue;

        for (int c = 0; c < GEO_NUM_COMPS; c++) {
            int16_t *dst = &buf->outXyz[c][buf->outOffset[s]];
            uint32_t word = region_word(buf, GEO_NUM_STREAMS * GEO_NUM_COMPS + s * GEO_NUM_COMPS + c);
            uint32_t src = SCSP_RAM_BASE + (WIN_WORD_BASE + word) * 2;
            uint32_t dma_bytes = (uint32_t)(nv & ~1) * 2;
            int k = 0;

            if (dma_bytes > 0 && dma_allowed((uint32_t)dst, src, dma_bytes)) {
                tbl[n_dma].count = dma_bytes;
                tbl[n_dma].dst = (uint32_t)dst & SCU_ADDR_MASK;
                tbl[n_dma].src = src & SCU_ADDR_MASK;
                n_dma++;
                k = nv & ~1;
            }
            for (; k < nv; k++)
                dst[k] = (int16_t)WIN16(word + k);
        }
    }

    if (n_dma > 0) {
        // Bit 31 on the last source ends the indirect table.
        tbl[n_dma - 1].src |= SCU_DMA_END;

        // IRQs masked from the level 0 idle wait to the start write; an ISR could start its own level 0 transfer.
        uint32_t sr = avr_irq_disable();
        while (SCU_DSTA & SCU_DSTA_D0_BUSY)
            ;
        SCU_D0R  = 0;
        SCU_D0W  = (uint32_t)g_dma_table & SCU_ADDR_MASK;
        SCU_D0C  = 0;
        SCU_D0AD = SCU_D0AD_READ4_WRITE4;
        SCU_D0MD = SCU_D0MD_INDIRECT;
        SCU_D0EN = SCU_D0EN_START;
        avr_irq_restore(sr);

        while (SCU_DSTA & SCU_DSTA_D0_BUSY)
            ;

        for (int i = 0; i < n_dma; i++)
            purge_cache_lines(tbl[i].dst, tbl[i].count);
    }

    g_avr.activeBuf = 0;
    return 0;
}
