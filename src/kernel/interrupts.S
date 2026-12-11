#include "../abi/syscall.h"

.text
.extern exception_dispatch
.extern irq_dispatch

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
    movq 120(%rsp), %rdi
    movq 128(%rsp), %rsi
    movq 136(%rsp), %rdx
    movq 144(%rsp), %r8
    xorq %rcx, %rcx
    cmpq $14, %rdi
    jne 1f
    movq %cr2, %rcx
1:
    andq $-16, %rsp
    call exception_dispatch
    testq %rax, %rax
    jnz user_return_from_ring3
2:
    cli
    hlt
    jmp 2b

irq_common:
    cld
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
    andq $-16, %rsp
    call irq_dispatch
    movq %r12, %rsp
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
    movq 112(%rsp), %rdi
    movq 64(%rsp), %rsi
    movq 72(%rsp), %rdx
    movq 96(%rsp), %rcx
    movq 104(%rsp), %r8
    call syscall_dispatch
    cmpq $ZX_SYS_EXIT, 112(%rsp)
    je user_return_from_ring3
    movq %rax, 112(%rsp) /* Return value replaces the saved user RAX. */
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
    iretq

user_return_from_ring3:
    cli
    movq user_saved_kernel_rsp(%rip), %rsp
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
