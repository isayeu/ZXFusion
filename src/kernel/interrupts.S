#include "../abi/syscall.h"

.text
.extern exception_dispatch
.extern irq_dispatch
.extern scheduler_fault
.extern scheduler_syscall_exit
.extern scheduler_syscall_switch
.extern scheduler_has_live_processes
.extern scheduler_idle_safe
.extern smap_active
.extern syscall_schedule_pending

/* Keep the GPR frame layout stable for the scheduler. Its x87/SSE image lives
   immediately below the frame, aligned to 16 bytes, above all C call frames. */
.macro SAVE_INTERRUPT_FPU
    andq $-16, %rsp
    subq $512, %rsp
    fxsave64 (%rsp)
.endm

.macro ISR_NO_ERROR vector
.global isr\vector
isr\vector:
    pushq $0
    pushq $\vector
    jmp isr_common
.endm

.macro ISR_ERROR vector
.global isr\vector
isr\vector:
    pushq $\vector
    jmp isr_common
.endm

ISR_NO_ERROR 0
ISR_NO_ERROR 1
ISR_NO_ERROR 2
ISR_NO_ERROR 3
ISR_NO_ERROR 4
ISR_NO_ERROR 5
ISR_NO_ERROR 6
ISR_NO_ERROR 7
ISR_ERROR    8
ISR_NO_ERROR 9
ISR_ERROR    10
ISR_ERROR    11
ISR_ERROR    12
ISR_ERROR    13
ISR_ERROR    14
ISR_NO_ERROR 15
ISR_NO_ERROR 16
ISR_ERROR    17
ISR_NO_ERROR 18
ISR_NO_ERROR 19
ISR_NO_ERROR 20
ISR_ERROR    21
ISR_NO_ERROR 22
ISR_NO_ERROR 23
ISR_NO_ERROR 24
ISR_NO_ERROR 25
ISR_NO_ERROR 26
ISR_NO_ERROR 27
ISR_NO_ERROR 28
ISR_ERROR    29
ISR_ERROR    30
ISR_NO_ERROR 31

.macro IRQ_STUB vector
.global irq\vector
irq\vector:
    pushq $0
    pushq $\vector
    jmp irq_common
.endm

IRQ_STUB 32
IRQ_STUB 33
IRQ_STUB 34
IRQ_STUB 35
IRQ_STUB 36
IRQ_STUB 37
IRQ_STUB 38
IRQ_STUB 39
IRQ_STUB 40
IRQ_STUB 41
IRQ_STUB 42
IRQ_STUB 43
IRQ_STUB 44
IRQ_STUB 45
IRQ_STUB 46
IRQ_STUB 47

isr_common:
    cld
    cmpb $0, smap_active(%rip)
    je 6f
    clac
6:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, %r12
    movq 120(%rsp), %rdi
    movq 128(%rsp), %rsi
    movq 136(%rsp), %rdx
    movq 144(%rsp), %r8
    xorq %rcx, %rcx
    cmpq $14, %rdi
    jne 1f
    movq %cr2, %rcx
1:
    SAVE_INTERRUPT_FPU
    call exception_dispatch
    cmpq $2, %rax
    je isr_schedule_fault
    cmpq $1, %rax
    jne 3f
    movq %r12, %rsp
    jmp restore_interrupt_frame
3:
    testq %rax, %rax
    jnz user_return_from_ring3
2:
    cli
    hlt
    jmp 2b

isr_schedule_fault:
    movq %r12, %rdi
    andq $-16, %rsp
    call scheduler_fault
    cmpq $1, %rax
    je user_return_from_ring3
    testq %rax, %rax
    jz scheduler_wait_idle
    movq %rax, %rsp
    jmp restore_interrupt_frame

irq_common:
    cld
    cmpb $0, smap_active(%rip)
    je 6f
    clac
6:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, %r12
    movq 120(%rsp), %rdi
    movq %rsp, %rsi
    SAVE_INTERRUPT_FPU
    call irq_dispatch
    testq %rax, %rax
    cmovneq %rax, %r12
    movq %r12, %rsp
    jmp restore_interrupt_frame

.global gdt_load
gdt_load:
    lgdt (%rdi)
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    ret

.global user_enter
user_enter:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, user_saved_kernel_rsp(%rip)
    SAVE_INTERRUPT_FPU
    /* rdx points at the new process's normalized interrupt frame. */
    fxrstor64 -512(%rdx)
    pushq $0x1b
    pushq %rsi
    pushfq
    popq %rax
    orq $0x200, %rax
    pushq %rax
    pushq $0x23
    pushq %rdi
    iretq

.global syscall_stub
syscall_stub:
    cld
    cmpb $0, smap_active(%rip)
    je 7f
    clac
7:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    /* int 0x80 supplies an iret frame but no vector/error pair. Normalize it
       to the same saved-frame layout used by IRQs and newly created tasks. */
    subq $16, %rsp
    leaq 16(%rsp), %rsi
    movq %rsp, %rdi
    movq $15, %rcx
    rep movsq
    movq $0, 120(%rsp)
    movq $0, 128(%rsp)
    movq 112(%rsp), %r15
    movq %r15, %rdi
    movq 64(%rsp), %rsi
    movq 72(%rsp), %rdx
    movq 96(%rsp), %rcx
    movq 104(%rsp), %r8
    movq %rsp, %r12
    SAVE_INTERRUPT_FPU
    movb $0, syscall_schedule_pending(%rip)
    cmpb $0, smap_active(%rip)
    je 8f
    stac
8:
    call syscall_dispatch
    cmpb $0, smap_active(%rip)
    je 9f
    clac
9:
    movq %rax, 112(%r12) /* Save the syscall result in the interrupted user frame. */
    cmpb $0, syscall_schedule_pending(%rip)
    jne syscall_schedule_switch
    cmpq $ZX_SYS_EXIT, %r15
    je syscall_schedule_exit
    cmpq $ZX_SYS_YIELD, %r15
    je syscall_schedule_switch
    cmpq $ZX_SYS_SLEEP, %r15
    je syscall_schedule_switch
    movq %r12, %rsp
    jmp restore_interrupt_frame

syscall_schedule_exit:
    movq %r12, %rdi
    andq $-16, %rsp
    call scheduler_syscall_exit
    cmpq $1, %rax
    je user_return_from_ring3
    testq %rax, %rax
    jz scheduler_wait_idle
    movq %rax, %rsp
    jmp restore_interrupt_frame

syscall_schedule_switch:
    movq %r12, %rdi
    andq $-16, %rsp
    call scheduler_syscall_switch
    testq %rax, %rax
    jz scheduler_wait_idle
    movq %rax, %rsp
    jmp restore_interrupt_frame

/* No runnable process remains. Sleep in the kernel until the PIT wakes a
   process; irq_common can then switch directly to its saved user frame. */
scheduler_wait_idle:
    /* A sleeping process may resume and reuse its syscall stack before the
       idle context is selected again. Keep idle frames on their own stack. */
    leaq scheduler_wait_stack_top(%rip), %rsp
    call scheduler_has_live_processes
    testq %rax, %rax
    jz user_return_from_ring3
1:
    movb $1, scheduler_idle_safe(%rip)
    sti
    hlt
    cli
    movb $0, scheduler_idle_safe(%rip)
    andq $-16, %rsp
    call scheduler_has_live_processes
    testq %rax, %rax
    jnz 1b
    jmp user_return_from_ring3

restore_interrupt_frame:
    /* SAVE_INTERRUPT_FPU aligns a temporary copy of the frame down before
       storing the FPU image.  The scheduler frame itself may be unaligned;
       keep its exact address for the GPR pops and iretq. */
    /* IRQs are still enabled after the common stub has entered.  Do not allow
       another interrupt to observe the half-restored GPR frame or replace
       %rsp between the pops and iretq; iretq restores the user's IF bit. */
    cli
    movq %rsp, %r11
    movq %rsp, %rax
    andq $-16, %rax
    /* Initial process frames carry a valid reset FPU image. */
    fxrstor64 -512(%rax)
    movq %r11, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    addq $16, %rsp
    iretq

user_return_from_ring3:
    cli
    movq user_saved_kernel_rsp(%rip), %rsp
    movq %rsp, %rax
    andq $-16, %rax
    fxrstor64 -512(%rax)
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret

.section .rodata
.align 8
.global isr_stub_table
isr_stub_table:
.quad isr0, isr1, isr2, isr3, isr4, isr5, isr6, isr7
.quad isr8, isr9, isr10, isr11, isr12, isr13, isr14, isr15
.quad isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
.quad isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31
.global irq_stub_table
irq_stub_table:
.quad irq32, irq33, irq34, irq35, irq36, irq37, irq38, irq39
.quad irq40, irq41, irq42, irq43, irq44, irq45, irq46, irq47

.section .bss
.align 8
user_saved_kernel_rsp:
.quad 0
.balign 16
scheduler_wait_stack:
.skip 16384
scheduler_wait_stack_top:
