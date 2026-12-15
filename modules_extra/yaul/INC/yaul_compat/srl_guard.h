/* Appended to the vendored Yaul headers that declare functions for hardware
 * or state that SGL or SRL own. The redeclarations add the "unavailable"
 * attribute, so a call from game code fails to compile with a message that
 * names the owner. The module's own sources are built with
 * YAUL_SRL_MODULE_BUILD and see the plain declarations.
 *
 * No include guard: each header defines YAUL_SRL_HDR_<name> after its last
 * declaration and then includes this file, so each section runs once. */

#if !defined(YAUL_SRL_MODULE_BUILD)

#define YAUL_SRL_OWNED(why) __attribute__ ((__unavailable__ (why)))

__BEGIN_DECLS

#if defined(YAUL_SRL_HDR_CPU_REGISTERS) && !defined(YAUL_SRL_GUARD_CPU_REGISTERS)
#define YAUL_SRL_GUARD_CPU_REGISTERS
static inline void cpu_reg_gbr_set(uint32_t) YAUL_SRL_OWNED("SGL keeps its work-area base in GBR");
static inline void cpu_reg_vbr_set(uint32_t) YAUL_SRL_OWNED("SGL and SRL install vectors in the BIOS table at VBR 0x06000000; use SRL::Interrupt");
#endif

#if defined(YAUL_SRL_HDR_CPU_FRT) && !defined(YAUL_SRL_GUARD_CPU_FRT)
#define YAUL_SRL_GUARD_CPU_FRT
#define YAUL_SRL_WHY "SRL::Timer owns the FRT (clock PHI/128, counter, vectors 0x64-0x66, IPRB); use SRL::Timer"
static inline void cpu_frt_count_set(uint16_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void cpu_frt_interrupt_priority_set(uint8_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_frt_init(uint8_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_frt_oca_set(uint16_t, cpu_frt_ihr_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_frt_ocb_set(uint16_t, cpu_frt_ihr_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_frt_ovi_set(cpu_frt_ihr_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
#undef YAUL_SRL_WHY
#endif

#if defined(YAUL_SRL_HDR_CPU_INTC) && !defined(YAUL_SRL_GUARD_CPU_INTC)
#define YAUL_SRL_GUARD_CPU_INTC
#define YAUL_SRL_WHY "SGL and SRL set the CPU vectors and IPRA/IPRB; use SRL::Interrupt"
static inline void cpu_intc_ihr_set(cpu_intc_interrupt_t, cpu_intc_ihr_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void cpu_intc_ihr_clear(cpu_intc_interrupt_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void cpu_intc_priority_a_set(uint16_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void cpu_intc_priority_b_set(uint16_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
#undef YAUL_SRL_WHY
#endif

#if defined(YAUL_SRL_HDR_CPU_DUAL) && !defined(YAUL_SRL_GUARD_CPU_DUAL)
#define YAUL_SRL_GUARD_CPU_DUAL
#define YAUL_SRL_WHY "SGL owns the slave SH-2 and the MINIT/SINIT protocol; use SRL::Slave or slSlaveFunc"
static inline void cpu_dual_master_notify(void) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void cpu_dual_slave_notify(void) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void cpu_dual_notification_wait(void) YAUL_SRL_OWNED(YAUL_SRL_WHY);
static inline void *cpu_dual_slave_stack_get(void) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_dual_comm_mode_set(cpu_dual_comm_mode_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_dual_master_set(cpu_dual_master_entry_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_dual_slave_set(cpu_dual_slave_entry_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
#undef YAUL_SRL_WHY
static inline void *cpu_dual_master_stack_get(void) YAUL_SRL_OWNED("SGL sets the master stack (MasterStack in workarea.c); __master_stack is only libfiber's placeholder");
#endif

#if defined(YAUL_SRL_HDR_CPU_DIVU) && !defined(YAUL_SRL_GUARD_CPU_DIVU)
#define YAUL_SRL_GUARD_CPU_DIVU
#define YAUL_SRL_WHY "SGL and SRL run the DIVU with its overflow interrupt off"
static inline void cpu_divu_interrupt_priority_set(uint8_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
extern void cpu_divu_ovfi_set(cpu_divu_ihr_t) YAUL_SRL_OWNED(YAUL_SRL_WHY);
#undef YAUL_SRL_WHY
#endif

__END_DECLS

#endif /* !YAUL_SRL_MODULE_BUILD */
