#include "libavr/avr_shared.h"

#define _STR(x) #x
#define STR(x)  _STR(x)

#define SCSP_68K_BASE        0x100000
#define ADDR_SCSP_RBC        (SCSP_68K_BASE + 0x0402)
#define ADDR_SCSP_TIMA       (SCSP_68K_BASE + 0x0418)
#define ADDR_SCSP_TIMB       (SCSP_68K_BASE + 0x041A)
#define ADDR_SCSP_SCIEB      (SCSP_68K_BASE + 0x041E)
#define ADDR_SCSP_SCIRE      (SCSP_68K_BASE + 0x0422)
#define ADDR_SCSP_SCILV0     (SCSP_68K_BASE + 0x0424)
#define ADDR_SCSP_SCILV1     (SCSP_68K_BASE + 0x0426)
#define ADDR_SCSP_SCILV2     (SCSP_68K_BASE + 0x0428)

// Prescale /8, count 0xFF: every prescaled clock raises Timer A.
#define TIMA_DEC_TICK        0x03FF
_Static_assert(TIMA_DEC_TICK == ((AVR_DEC_TIMER_TACTL << 8) | 0xFF), "TIMA_DEC_TICK must match AVR_DEC_TIMER_TACTL");
// Prescale /128 from count 0: 32768 samples between interrupts.
#define TIM_FAR              0x0700

#define REG(addr)  (*(volatile unsigned short *)(addr))

void timer_a_isr(void) __attribute__((interrupt));

void timer_a_isr(void)
{
    REG(ADDR_SCSP_TIMA)  = TIMA_DEC_TICK;
    // Ack several instructions before rte so the SCSP IRQ line is low at return.
    REG(ADDR_SCSP_SCIRE) = 0x0040;

    REG(AVR_SRAM_DEC_COUNTER) = (REG(AVR_SRAM_DEC_COUNTER) - AVR_DEC_TIMER_N) & REG(AVR_SRAM_RING_MASK);
}

void timer_b_isr(void) __attribute__((interrupt));

void timer_b_isr(void)
{
    REG(ADDR_SCSP_TIMB)  = TIM_FAR;
    REG(ADDR_SCSP_SCIRE) = 0x0080;

    // Park only if a target is set; spurious far-timer interrupts do nothing.
    if (REG(AVR_SRAM_AUTOPARK_TARGET)) {
        REG(AVR_SRAM_AUTOPARK_TARGET) = 0;
        REG(ADDR_SCSP_RBC) = REG(AVR_SRAM_RBC_PARKING);
        REG(AVR_SRAM_AUTOPARK_DONE) = 1;
    }
}

void main_loop(void) __attribute__((noreturn, used));

void main_loop(void)
{
    REG(AVR_SRAM_68K_PROGRESS) = AVR_68K_PROGRESS_RUNNING;
    for (;;) ;
}

void _start(void) __attribute__((section(".text.startup"), noreturn));

void _start(void)
{
    __asm__ volatile (
        "move.l #" STR(AVR_68K_STACK_TOP) ", %%sp\n"
        "move.w #0x2700, %%sr\n"

        "lea    _fault_buserr(%%pc), %%a1\n"
        "move.l %%a1, (0x08).l\n"
        "move.l %%a1, (0x0C).l\n"
        "lea    _fault_other(%%pc), %%a1\n"
        "move.l %%a1, (0x10).l\n"
        "move.l %%a1, (0x14).l\n"
        "move.l %%a1, (0x18).l\n"
        "move.l %%a1, (0x1C).l\n"
        "move.l %%a1, (0x20).l\n"
        "move.l %%a1, (0x28).l\n"
        "move.l %%a1, (0x2C).l\n"
        "move.l %%a1, (0x60).l\n"

        "lea    timer_a_isr(%%pc), %%a1\n"
        "move.l %%a1, (0x64).l\n"
        "lea    timer_b_isr(%%pc), %%a1\n"
        "move.l %%a1, (0x68).l\n"

        "bra.s  _skip_fault\n"

        // Group-0 (bus/address error) frame is 14 bytes: SR at 8(sp), address at 2(sp), PC at 10(sp).
        "_fault_buserr:\n"
        "move.w #" STR(AVR_68K_PROGRESS_BUSERR) ", (" STR(AVR_SRAM_68K_PROGRESS) ").l\n"
        "move.w 8(%%sp), (" STR(AVR_SRAM_FAULT_SR) ").l\n"
        "move.w 2(%%sp), (" STR(AVR_SRAM_FAULT_ADDR_HI) ").l\n"
        "move.w 4(%%sp), (" STR(AVR_SRAM_FAULT_ADDR_LO) ").l\n"
        "move.w 10(%%sp), (" STR(AVR_SRAM_FAULT_PC_HI) ").l\n"
        "move.w 12(%%sp), (" STR(AVR_SRAM_FAULT_PC_LO) ").l\n"
        "bra.s  _fault_spin\n"

        // Other vectors: SR at 0(sp), PC at 2(sp).
        "_fault_other:\n"
        "move.w #" STR(AVR_68K_PROGRESS_FAULT) ", (" STR(AVR_SRAM_68K_PROGRESS) ").l\n"
        "move.w (%%sp), (" STR(AVR_SRAM_FAULT_SR) ").l\n"
        "move.w 2(%%sp), (" STR(AVR_SRAM_FAULT_PC_HI) ").l\n"
        "move.w 4(%%sp), (" STR(AVR_SRAM_FAULT_PC_LO) ").l\n"

        "_fault_spin:\n"
        "bra.s  _fault_spin\n"

        "_skip_fault:\n"
        // Timer A (bit 6) is level 1, autovector 0x64. Timer B (bit 7) is level 2, autovector 0x68.
        "move.w #0x0040, (" STR(ADDR_SCSP_SCILV0) ").l\n"
        "move.w #0x0080, (" STR(ADDR_SCSP_SCILV1) ").l\n"
        "move.w #0x0000, (" STR(ADDR_SCSP_SCILV2) ").l\n"
        "move.w #" STR(TIM_FAR) ", (" STR(ADDR_SCSP_TIMA) ").l\n"
        "move.w #" STR(TIM_FAR) ", (" STR(ADDR_SCSP_TIMB) ").l\n"
        "move.w #0x00C0, (" STR(ADDR_SCSP_SCIEB) ").l\n"
        "clr.w  (" STR(AVR_SRAM_DEC_COUNTER) ").l\n"
        "clr.w  (" STR(AVR_SRAM_AUTOPARK_TARGET) ").l\n"
        "clr.w  (" STR(AVR_SRAM_AUTOPARK_DONE) ").l\n"
        "movea.l (" STR(AVR_SRAM_RING_BASE) ").l, %%a0\n"

        // At SR=0x2700, wait for a non-zero ring base word, then clear pending A/B, arm Timer A,
        // report DEC_SYNCED and drop to SR=0x2000.
        "0:\n"
        "tst.w  (%%a0)\n"
        "beq.s  0b\n"

        "move.w #0x00C0, (" STR(ADDR_SCSP_SCIRE) ").l\n"
        "move.w #" STR(TIMA_DEC_TICK) ", (" STR(ADDR_SCSP_TIMA) ").l\n"
        "move.w #1, (" STR(AVR_SRAM_DEC_SYNCED) ").l\n"
        "move.w #0x2000, %%sr\n"
        "jmp    main_loop\n"
        ::: "a0", "a1", "cc", "memory"
    );
    __builtin_unreachable();
}
