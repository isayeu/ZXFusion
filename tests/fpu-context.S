#include "../src/abi/syscall.h"

/* Guest regression: lazy-page faults, IRQ preemption, syscalls and sleeps
   must preserve x87, MXCSR and both ends of the SSE register bank. */
.section .text
.global _start
_start:
    pushq %rbx
    movl $1, %eax
    xorl %ecx, %ecx
    cpuid
    testl $0x08000000, %ecx
    popq %rbx
    jnz failure
    movdqa pattern(%rip), %xmm0
    movdqa pattern(%rip), %xmm15
    ldmxcsr rounding(%rip)
    fld1
    /* Pure BSS page: first touch invokes the lazy allocator. */
    movb $1, lazy_page(%rip)
    call check_state
    movq $100, %r14
1:
    movq $ZX_SYS_SLEEP, %rax
    movq $1, %rdi
    int $0x80
    call check_state
    /* Spend time in ring 3 so IRQ preemption is exercised as well. */
    movq $1000000, %rcx
2:  decq %rcx
    jnz 2b
    call check_state
    decq %r14
    jnz 1b
    leaq success(%rip), %rdi
    movq $success_end-success, %rsi
    jmp report

check_state:
    movdqa pattern(%rip), %xmm1
    pcmpeqb %xmm0, %xmm1
    pmovmskb %xmm1, %eax
    cmpl $65535, %eax
    jne failure
    movdqa pattern(%rip), %xmm1
    pcmpeqb %xmm15, %xmm1
    pmovmskb %xmm1, %eax
    cmpl $65535, %eax
    jne failure
    stmxcsr scratch(%rip)
    cmpl $0x3f80, scratch(%rip)
    jne failure
    fstl scratch(%rip)
    movabsq $0x3ff0000000000000, %rax
    cmpq %rax, scratch(%rip)
    jne failure
    ret

failure:
    leaq failed(%rip), %rdi
    movq $failed_end-failed, %rsi
report:
    movq $ZX_SYS_WRITE, %rax
    int $0x80
    movq $ZX_SYS_EXIT, %rax
    int $0x80
3:  jmp 3b

.section .rodata
.balign 16
pattern: .quad 0x0123456789abcdef, 0xfedcba9876543210
rounding: .long 0x3f80
success: .ascii "FPU CONTEXT PASS: LAZY FAULT, IRQ, SYSCALL, SLEEP, AVX OFF"
success_end:
failed: .ascii "FPU CONTEXT FAIL"
failed_end:
.section .data
.balign 8
scratch: .quad 0
.section .bss
.balign 4096
lazy_page: .skip 4096
