#ifndef LIBAVR_HW_H
#define LIBAVR_HW_H

#include "libavr/avr_types.h"

#define AVR_REG16(addr)  (*(volatile uint16_t *)(addr))
#define AVR_REG32(addr)  (*(volatile uint32_t *)(addr))

#define SCSP_RAM_BASE    0x25A00000
#define SCSP_RAM_SIZE    0x00080000
#define SCSP_REG_BASE    0x25B00000

#define SCSP_MVOL        (SCSP_REG_BASE + 0x0400)
#define SCSP_RBC         (SCSP_REG_BASE + 0x0402)
#define SCSP_TIMB        (SCSP_REG_BASE + 0x041A)
#define SCSP_SCIEB       (SCSP_REG_BASE + 0x041E)
#define SCSP_SCIRE       (SCSP_REG_BASE + 0x0422)
#define SCSP_SCILV0      (SCSP_REG_BASE + 0x0424)
#define SCSP_SCILV1      (SCSP_REG_BASE + 0x0426)
#define SCSP_SCILV2      (SCSP_REG_BASE + 0x0428)
#define SCSP_MCIEB       (SCSP_REG_BASE + 0x042A)
#define SCSP_MCIRE       (SCSP_REG_BASE + 0x042E)
#define SCSP_DSP_COEF_BASE  (SCSP_REG_BASE + 0x0700)
#define SCSP_DSP_MADRS_BASE (SCSP_REG_BASE + 0x0780)
#define SCSP_DSP_MPRO_BASE  (SCSP_REG_BASE + 0x0800)

// MVOL bit 9 (MEM4MB) selects 512 KB sound RAM. With only this bit set, master volume is 0.
#define SCSP_MVOL_MEM4MB   0x0200
#define SCSP_INT_TIMER_A   0x0040
#define SCSP_INT_TIMER_B   0x0080

#define SCU_D0R   AVR_REG32(0x25FE0000)
#define SCU_D0W   AVR_REG32(0x25FE0004)
#define SCU_D0C   AVR_REG32(0x25FE0008)
#define SCU_D0AD  AVR_REG32(0x25FE000C)
#define SCU_D0EN  AVR_REG32(0x25FE0010)
#define SCU_D0MD  AVR_REG32(0x25FE0014)
#define SCU_DSTA  AVR_REG32(0x25FE007C)

// Level 0 busy: bit 4 operating, bit 5 standby, bit 16 interrupted.
#define SCU_DSTA_D0_BUSY    0x00010030u
#define SCU_D0AD_READ4_WRITE4 0x00000102
#define SCU_D0EN_START      0x00000101
#define SCU_D0MD_INDIRECT   0x01010107
#define SCU_DMA_END         (1u << 31)
#define SCU_ADDR_MASK       0x07FFFFFFu

typedef struct {
    uint32_t count;
    uint32_t dst;
    uint32_t src;
} avr_dma_entry_t;

#define SH2_DVSR        (*(volatile int32_t *)0xFFFFFF00)
#define SH2_DVDNT       (*(volatile int32_t *)0xFFFFFF04)
#define SH2_CACHE_PURGE_AREA  0x40000000u
#define SH2_CACHE_LINE        16u
#define SH2_UNCACHED          0x20000000u

static inline uint32_t avr_irq_disable(void)
{
    uint32_t sr;
    __asm__ volatile ("stc sr, %0" : "=r"(sr));
    __asm__ volatile ("ldc %0, sr" : : "r"(sr | 0xF0u) : "memory");
    return sr;
}

static inline void avr_irq_restore(uint32_t sr)
{
    __asm__ volatile ("ldc %0, sr" : : "r"(sr) : "memory");
}

#endif
