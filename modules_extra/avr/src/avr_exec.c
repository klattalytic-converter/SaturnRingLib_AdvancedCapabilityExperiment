#include "avr_internal.h"

// TIMB value for "interrupt no earlier than `samples` samples from now".
// The first prescaled clock comes 1..2^p samples after the write.
static uint16_t avr_timer_b_value(uint32_t samples)
{
    uint32_t p;
    uint32_t ticks = 256;

    // Smallest prescale p whose tick count fits the 256-step counter. ticks = ceil((samples-1)/2^p)+1 never fires early.
    for (p = 0; p < 8; p++) {
        ticks = ((samples + (1u << p) - 2) >> p) + 1;
        if (ticks <= 256)
            break;
    }
    if (p == 8) {
        p = 7;
        ticks = 256;
    }
    return (uint16_t)((p << 8) | ((256 - ticks) & 0xFF));
}

static void avr_write_batch_madrs(const AvrBuffer *buf, uint32_t offset)
{
    volatile uint16_t *madrs_reg = (volatile uint16_t *)SCSP_DSP_MADRS_BASE;

    for (int i = 0; i <= MADRS_OUT(GEO_NUM_STREAMS - 1, GEO_NUM_COMPS - 1); i++) {
        if (i != MADRS_CONST)
            madrs_reg[i] = (uint16_t)((buf->baseMadrs[i] + offset) & AVR_RING_MASK);
    }
}

int avrBegin(AvrBuffer *buf, const int16_t *const matrices[AVR_MAX_STREAMS])
{
    if (!g_avr.initialized || !buf || !buf->active || !buf->uploaded || !matrices || !matrices[0])
        return -1;

    if (g_avr.activeBuf && avrWait(g_avr.activeBuf) != 0)
        return -1;

    // Timer B stays masked until the batch is armed, so a far-timer Timer B interrupt cannot park it.
    AVR_REG16(SCSP_SCIEB) = SCSP_INT_TIMER_A;

    for (int s = 0; s < GEO_NUM_STREAMS; s++) {
        const int16_t *mat = matrices[0];
        if (s < buf->nStreams && matrices[s])
            mat = matrices[s];
        dsp_write_coef(s, mat);
    }

    AVR_RING16(SRAM_CONST_WORD) = GEO_CONST_W;

    // Samples until TIMB fires: region length + one Timer A tick + unpark latency + head start + 1.
    uint16_t timb = avr_timer_b_value((uint32_t)buf->slen + AVR_DEC_TIMER_N +
                                      AVR_UNPARK_LATENCY + AVR_HEAD_START + 1);

    AVR_SRAM16(AVR_SRAM_AUTOPARK_DONE) = 0;
    AVR_SRAM16(AVR_SRAM_AUTOPARK_TARGET) = 1;

    uint32_t dec = avr_read_dec_counter();

    // MADRS is set for counter value 'next': unpark only if the tick reads 'next', else retry.
    for (int attempt = 0; attempt < AVR_BEGIN_ATTEMPTS; attempt++) {
        uint32_t next = (dec - AVR_DEC_TIMER_N) & AVR_RING_MASK;
        avr_write_batch_madrs(buf, (uint32_t)(1 + AVR_UNPARK_LATENCY + AVR_HEAD_START) - next);

        uint32_t sr = avr_irq_disable();
        if (avr_read_dec_counter() == dec) {
            uint32_t cur;
            if (avr_wait_dec_tick(dec, &cur) != 0) {
                avr_irq_restore(sr);
                break;
            }
            if (cur == next) {
                avr_dsp_unpark();
                AVR_REG16(SCSP_TIMB) = timb;
                AVR_REG16(SCSP_SCIRE) = SCSP_INT_TIMER_B;
                AVR_REG16(SCSP_SCIEB) = SCSP_INT_TIMER_A | SCSP_INT_TIMER_B;
                g_avr.activeBuf = buf;
                avr_irq_restore(sr);
                return 0;
            }
        }
        avr_irq_restore(sr);
        dec = avr_read_dec_counter();
    }

    AVR_SRAM16(AVR_SRAM_AUTOPARK_TARGET) = 0;
    return -1;
}

int avrBeginUniform(AvrBuffer *buf, const int16_t *matrix)
{
    const int16_t *matrices[AVR_MAX_STREAMS] = { matrix, matrix, matrix, matrix, matrix };
    return avrBegin(buf, matrices);
}

// 15 entries (180 bytes) in the SCU indirect table; the 256-byte alignment is the size rounded up.
static avr_dma_entry_t g_dma_table[GEO_NUM_STREAMS * GEO_NUM_COMPS] __attribute__((aligned(256)));

static int avr_dma_allowed(uint32_t dst, uint32_t src, uint32_t bytes)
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
static void avr_purge_cache_lines(uint32_t addr, uint32_t bytes)
{
    uint32_t end = addr + bytes;

    for (uint32_t line = addr & ~(SH2_CACHE_LINE - 1); line < end; line += SH2_CACHE_LINE)
        AVR_REG32(SH2_CACHE_PURGE_AREA | (line & 0x1FFFFFFFu)) = 0;
}

int avrWait(AvrBuffer *buf)
{
    if (!buf || buf != g_avr.activeBuf)
        return -1;

    if (avr_wait_sram_nonzero(AVR_SRAM_AUTOPARK_DONE, AVR_TIMEOUT_PARK) != 0) {
        AVR_REG16(SCSP_SCIEB) = SCSP_INT_TIMER_A;
        AVR_SRAM16(AVR_SRAM_AUTOPARK_TARGET) = 0;
        avr_dsp_park();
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
            uint32_t word = output_region_base(MADRS_OUT(s, c), buf->slen) + buf->sramOffset;
            uint32_t src = SCSP_RAM_BASE + (AVR_RING_WORD_BASE + word) * 2;
            uint32_t dma_bytes = (uint32_t)(nv & ~1) * 2;
            int k = 0;

            if (dma_bytes > 0 && avr_dma_allowed((uint32_t)dst, src, dma_bytes)) {
                tbl[n_dma].count = dma_bytes;
                tbl[n_dma].dst = (uint32_t)dst & SCU_ADDR_MASK;
                tbl[n_dma].src = src & SCU_ADDR_MASK;
                n_dma++;
                k = nv & ~1;
            }
            for (; k < nv; k++)
                dst[k] = (int16_t)AVR_RING16(word + k);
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
            avr_purge_cache_lines(tbl[i].dst, tbl[i].count);
    }

    g_avr.activeBuf = 0;
    return 0;
}

static inline int16_t avr_sat16(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

// (v * rz) >> 8 without a 64-bit product: rz = hi * 256 + lo.
static inline int16_t avr_scale(int16_t v, int32_t rz)
{
    return avr_sat16(v * (rz >> 8) + ((v * (rz & 0xFF)) >> 8));
}

#define AVR_DIVU_PAD_32 __asm__ volatile( \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop" ::: "memory")

#define AVR_DIVU_PAD_12 __asm__ volatile( \
    "nop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop" ::: "memory")

void avrPerspectiveDivide(int16_t *xs, int16_t *ys, const int16_t *zs,
                          int n, int16_t focal, int16_t z_near)
{
    if (n <= 0 || !xs || !ys || !zs)
        return;
    if (z_near < 1)
        z_near = 1;

    int32_t dividend = (int32_t)focal << 8;

    int16_t z = zs[0] < z_near ? z_near : zs[0];
    SH2_DVSR = z;
    SH2_DVDNT = dividend;
    // The nops cover the 39-cycle divide. DVSR/DVDNT are not saved by interrupts, so an ISR that
    // divides in between corrupts the result.
    AVR_DIVU_PAD_32;
    int32_t prev_rz = SH2_DVDNT;

    for (int i = 1; i < n; i++) {
        z = zs[i] < z_near ? z_near : zs[i];
        SH2_DVSR = z;
        SH2_DVDNT = dividend;

        xs[i - 1] = avr_scale(xs[i - 1], prev_rz);
        ys[i - 1] = avr_scale(ys[i - 1], prev_rz);

        AVR_DIVU_PAD_12;
        prev_rz = SH2_DVDNT;
    }

    xs[n - 1] = avr_scale(xs[n - 1], prev_rz);
    ys[n - 1] = avr_scale(ys[n - 1], prev_rz);
}
