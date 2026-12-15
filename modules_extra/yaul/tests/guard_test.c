/* Negative test for INC/yaul_compat/srl_guard.h. Not part of any build.
 *
 * Every line that starts with "cpu_" calls a Yaul function for hardware that
 * SGL or SRL own, and each one must fail to compile with an "is unavailable"
 * error that names the owner. The calls cast to void use functions the guard
 * allows and must compile. Run from a project that enables the module:
 *
 *   make yaul_guard_test SRL_INSTALL_ROOT=../..
 *
 * The target compiles this file as C and as C++ and counts the errors. */

#include <fiber.h>

#include <cpu/divu.h>
#include <cpu/dual.h>
#include <cpu/frt.h>
#include <cpu/intc.h>
#include <cpu/registers.h>

static void
handler(void)
{
}

void
guard_test(void)
{
    (void)cpu_intc_mask_get();
    (void)cpu_reg_sr_get();
    (void)cpu_dual_executor_get();
    (void)cpu_frt_count_get();

    cpu_reg_gbr_set(0x06000000);
    cpu_reg_vbr_set(0x06000000);

    cpu_frt_count_set(0);
    cpu_frt_interrupt_priority_set(1);
    cpu_frt_init(CPU_FRT_CLOCK_DIV_8);
    cpu_frt_oca_set(100, handler);
    cpu_frt_ocb_set(100, handler);
    cpu_frt_ovi_set(handler);

    cpu_intc_ihr_set(CPU_INTC_INTERRUPT_FRT_OVI, handler);
    cpu_intc_ihr_clear(CPU_INTC_INTERRUPT_FRT_OVI);
    cpu_intc_priority_a_set(0);
    cpu_intc_priority_b_set(0);

    cpu_dual_master_notify();
    cpu_dual_slave_notify();
    cpu_dual_notification_wait();
    cpu_dual_slave_stack_get();
    cpu_dual_comm_mode_set(CPU_DUAL_ENTRY_POLLING);
    cpu_dual_master_set(handler);
    cpu_dual_slave_set(handler);
    cpu_dual_master_stack_get();

    cpu_divu_interrupt_priority_set(1);
    cpu_divu_ovfi_set(handler);
}
