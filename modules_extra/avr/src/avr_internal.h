#ifndef LIBAVR_AVR_INTERNAL_H
#define LIBAVR_AVR_INTERNAL_H

#include "libavr/avr.h"
#include "libavr/avr_shared.h"
#include "avr_hw.h"
#include "avr_dsp_program.h"

typedef struct {
    int initialized;

    uint32_t sramNextFree;

    AvrBuffer *buffers[AVR_MAX_BUFFERS];
    int nBuffers;
    AvrBuffer *activeBuf;

    uint32_t isrVecTimerA;
    uint32_t isrVecTimerB;
} AvrState;

extern AvrState g_avr;

extern const uint8_t _avr_68k_bin_start[];
extern const uint8_t _avr_68k_bin_end[];

#define AVR_SRAM16(byte_offset)  AVR_REG16(SCSP_RAM_BASE + (byte_offset))
#define AVR_RING16(word)  (((volatile uint16_t *)SCSP_RAM_BASE)[AVR_RING_WORD_BASE + (word)])

#define AVR_SPIN_DELAY        200
#define AVR_TIMEOUT_SYNC      60000
#define AVR_TIMEOUT_PARK      10000
#define AVR_TIMEOUT_DEC_TICK  4000
#define AVR_BEGIN_ATTEMPTS    4

static inline void avr_dsp_park(void)
{
    AVR_REG16(SCSP_RBC) = AVR_RBC_PARKING;
}

static inline void avr_dsp_unpark(void)
{
    AVR_REG16(SCSP_RBC) = AVR_RBC_MAIN;
}

static inline uint32_t avr_read_dec_counter(void)
{
    return AVR_SRAM16(AVR_SRAM_DEC_COUNTER);
}

static inline void avr_spin_delay(void)
{
    for (volatile int d = 0; d < AVR_SPIN_DELAY; d++)
        ;
}

static inline int avr_wait_sram_nonzero(uint32_t byte_offset, int max_iter)
{
    for (int i = 0; i < max_iter; i++) {
        if (AVR_SRAM16(byte_offset) != 0)
            return 0;
        avr_spin_delay();
    }
    return -1;
}

static inline int avr_wait_dec_tick(uint32_t prev, uint32_t *dec)
{
    for (int i = 0; i < AVR_TIMEOUT_DEC_TICK; i++) {
        uint32_t cur = avr_read_dec_counter();
        if (cur != prev) {
            *dec = cur;
            return 0;
        }
    }
    return -1;
}

#endif
