/*
 * ViNext-OS v8.0 — x86-64 Interrupt Service Routine (ISR) Stubs
 * Saves caller-saved GPRs, passes vector number in %rdi, returns via iretq.
 */
.section .text
.code64
.extern x64_isr_handler

.macro ISR_NOERR vec
.global isr_stub_\vec
isr_stub_\vec:
    pushq $0
    pushq $\vec
    jmp isr_common
.endm

.macro ISR_ERR vec
.global isr_stub_\vec
isr_stub_\vec:
    pushq $\vec
    jmp isr_common
.endm

ISR_NOERR 0   /* #DE Divide Error */
ISR_NOERR 3   /* #BP Breakpoint */
ISR_NOERR 6   /* #UD Invalid Opcode */
ISR_ERR   8   /* #DF Double Fault */
ISR_ERR   13  /* #GP General Protection */
ISR_ERR   14  /* #PF Page Fault */
ISR_NOERR 32  /* IRQ0: PIT/APIC 10 kHz timer */
ISR_NOERR 255 /* Default/spurious */

isr_common:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11

    movq 72(%rsp), %rdi /* vector */
    movq 80(%rsp), %rsi /* error code */
    call x64_isr_handler

    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rax
    addq $16, %rsp
    iretq
