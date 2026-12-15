#include <sgl.h>
#include "avr_internal.h"

AvrState g_avr;

// 68K reset vectors: SSP = AVR_68K_STACK_TOP (0x1000), PC = AVR_68K_LOAD_ADDR (0x400).
static void avr_write_vectors(void)
{
    AVR_SRAM16(0x00) = 0x0000;
    AVR_SRAM16(0x02) = AVR_68K_STACK_TOP;
    AVR_SRAM16(0x04) = 0x0000;
    AVR_SRAM16(0x06) = AVR_68K_LOAD_ADDR;
}

// SNDOFF holds the 68K in reset while sound RAM is rewritten; SNDON restarts it at the reset vectors.
static void avr_smpc_sound(bool on)
{
    bool failed = on ? slSoundOnWait() : slSoundOffWait();
    if (!failed)
        return;

    if (on)
        slSoundOn();
    else
        slSoundOff();
    slSynch();
    slSynch();
}

static void avr_scsp_init(void)
{
    volatile uint16_t *sram = (volatile uint16_t *)SCSP_RAM_BASE;

    avr_smpc_sound(false);

    // MEM4MB selects 512 KB sound RAM and leaves master volume at 0. Must precede any sound RAM access.
    AVR_REG16(SCSP_MVOL) = SCSP_MVOL_MEM4MB;
    // No SCSP interrupts to the 68K (SCIEB) or the SH-2/SCU (MCIEB) while sound RAM is loaded.
    AVR_REG16(SCSP_SCIEB) = 0;
    AVR_REG16(SCSP_MCIEB) = 0;
    // A leftover DSP program could write the main ring while the load runs.
    dsp_clear_mpro();
    avr_dsp_park();

    for (uint32_t i = 0; i < SCSP_RAM_SIZE / 2; i++)
        sram[i] = 0;

    avr_write_vectors();

    {
        const uint8_t *src = _avr_68k_bin_start;
        uint32_t size = (uint32_t)(_avr_68k_bin_end - _avr_68k_bin_start);
        // Sound RAM takes 16-bit accesses from the SH-2, so the blob is packed as big-endian words.
        for (uint32_t i = 0; i < size; i += 2) {
            uint16_t lo = (i + 1 < size) ? src[i + 1] : 0;
            sram[(AVR_68K_LOAD_ADDR + i) / 2] = (uint16_t)((src[i] << 8) | lo);
        }
    }

    // Ring base, mask and parked RBC go through the shared block, so one prebuilt 68K blob serves every AVR_RING_RBL.
    AVR_SRAM16(AVR_SRAM_RING_BASE) = (uint16_t)((AVR_RING_WORD_BASE * 2) >> 16);
    AVR_SRAM16(AVR_SRAM_RING_BASE + 2) = (uint16_t)(AVR_RING_WORD_BASE * 2);
    AVR_SRAM16(AVR_SRAM_RING_MASK) = AVR_RING_MASK;
    AVR_SRAM16(AVR_SRAM_RBC_PARKING) = AVR_RBC_PARKING;

    AVR_REG16(SCSP_SCILV0) = 0;
    AVR_REG16(SCSP_SCILV1) = 0;
    AVR_REG16(SCSP_SCILV2) = 0;
    AVR_REG16(SCSP_SCIRE) = 0xFFFF;
    AVR_REG16(SCSP_MCIRE) = 0xFFFF;

    avr_smpc_sound(true);
}

// Parked while ring[1] is seeded and the sentinel is loaded, then unparked. ring[0] is non-zero for one sample only; the 68K starts Timer A then.
static int avr_sync_dec(void)
{
    int16_t coef[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];
    uint64_t mpro[DSP_TOTAL_STEPS];

    avr_dsp_park();

    for (uint32_t a = 0; a < AVR_RING_WORDS; a++)
        AVR_RING16(a) = 0;
    AVR_RING16(1) = SENTINEL_SEED;

    dsp_build_sentinel_tables(coef, madrs);
    dsp_build_sentinel_program(mpro);
    dsp_write_coef_table(coef);
    dsp_write_madrs(madrs);
    dsp_write_mpro(mpro);

    AVR_SRAM16(AVR_SRAM_DEC_SYNCED) = 0;

    avr_dsp_unpark();
    int rc = avr_wait_sram_nonzero(AVR_SRAM_DEC_SYNCED, AVR_TIMEOUT_SYNC);
    avr_dsp_park();
    if (rc != 0)
        return rc;

    for (uint32_t a = 0; a < AVR_RING_WORDS; a++)
        AVR_RING16(a) = 0;

    return 0;
}

// Set by avrDspConfigure; the arrays stay caller-owned and are read again at each avrInit().
static AvrDspConfig g_avr_dsp_cfg;
static int g_avr_dsp_cfg_set;

static const AvrDspConfig *avr_dsp_cfg(void)
{
    return g_avr_dsp_cfg_set ? &g_avr_dsp_cfg : 0;
}

static void avr_load_geometry_program(void)
{
    int16_t coef[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];
    uint64_t mpro[DSP_TOTAL_STEPS];

    dsp_build_program(mpro, coef, avr_dsp_cfg());
    dsp_build_madrs(madrs, 1, 0);

    dsp_write_coef_table(coef);
    dsp_write_madrs(madrs);
    dsp_write_mpro(mpro);
}

int avrDspConfigure(const AvrDspConfig *cfg)
{
    if (g_avr.initialized)
        return AVR_DSP_ERR_BUSY;

    int rc = avrDspValidate(cfg, 0);
    if (rc != AVR_DSP_OK)
        return rc;

    g_avr_dsp_cfg_set = cfg != 0;
    if (cfg)
        g_avr_dsp_cfg = *cfg;
    return AVR_DSP_OK;
}

int avrDspSetUserCoef(int index, int16_t value)
{
    if (!g_avr.initialized || index < 0 || index >= AVR_DSP_USER_COEF_COUNT)
        return -1;

    ((volatile uint16_t *)SCSP_DSP_COEF_BASE)[AVR_DSP_USER_COEF_FIRST + index] = (uint16_t)value;
    return 0;
}

int avrInit(void)
{
    // Checked before any hardware access, since the caller may have changed its arrays.
    int rc = avrDspValidate(avr_dsp_cfg(), 0);
    if (rc != AVR_DSP_OK)
        return rc;

    // Re-init: deactivate the old buffers before the state is cleared (see avrShutdown).
    if (g_avr.initialized)
        avrShutdown();
    g_avr = (AvrState){0};

    avr_scsp_init();
    if (avr_sync_dec() != 0)
        return -1;
    avr_load_geometry_program();

    g_avr.isrVecTimerA = ((uint32_t)AVR_SRAM16(0x64) << 16) | AVR_SRAM16(0x66);
    g_avr.isrVecTimerB = ((uint32_t)AVR_SRAM16(0x68) << 16) | AVR_SRAM16(0x6A);

    g_avr.initialized = 1;
    return 0;
}

// avrReset deactivates the buffers first: avrDestroyBuffer trusts buf->active and sramNextFree,
// so a buffer left active could rewind sramNextFree under a live one.
void avrShutdown(void)
{
    avrReset();
    avr_dsp_park();
    g_avr = (AvrState){0};
}

void avrReset(void)
{
    if (g_avr.activeBuf)
        avrWait(g_avr.activeBuf);

    for (int i = 0; i < g_avr.nBuffers; i++)
        g_avr.buffers[i]->active = 0;

    g_avr.nBuffers = 0;
    g_avr.sramNextFree = 0;
    g_avr.activeBuf = 0;
}

void avrRepairVectors(void)
{
    if (!g_avr.initialized)
        return;

    avr_write_vectors();

    AVR_SRAM16(0x64) = (uint16_t)(g_avr.isrVecTimerA >> 16);
    AVR_SRAM16(0x66) = (uint16_t)(g_avr.isrVecTimerA);
    AVR_SRAM16(0x68) = (uint16_t)(g_avr.isrVecTimerB >> 16);
    AVR_SRAM16(0x6A) = (uint16_t)(g_avr.isrVecTimerB);
}
