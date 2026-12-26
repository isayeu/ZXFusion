#include "../abi/syscall.h"

.section .text
.global _start
.type _start, @function
_start:
    movq $ZX_SYS_RANDOM, %rax
    leaq __stack_chk_guard(%rip), %rdi
    movq $8, %rsi
    int $0x80
    andq $-256, __stack_chk_guard(%rip)
    call zx_main
    call zx_exit
1:
    jmp 1b

.global __stack_chk_fail
.type __stack_chk_fail, @function
__stack_chk_fail:
    movq $1, %rdi
    call zx_exit_status
2:
    jmp 2b

/* Compiler-generated aggregate copies in freestanding user applications. */
.global memcpy
.type memcpy, @function
memcpy:
    movq %rdi, %rax
    movq %rdx, %rcx
    rep movsb
    ret

.section .data
.balign 8
.global __stack_chk_guard
.type __stack_chk_guard, @object
.size __stack_chk_guard, 8
__stack_chk_guard:
    .quad 0x00a5c3e1f2d4b600

.section .text
