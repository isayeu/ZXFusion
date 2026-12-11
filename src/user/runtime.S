.section .text
.global _start
.type _start, @function
_start:
    call zx_main
    call zx_exit
1:
    jmp 1b

/* Compiler-generated aggregate copies in freestanding user applications. */
.global memcpy
.type memcpy, @function
memcpy:
    movq %rdi, %rax
    movq %rdx, %rcx
    rep movsb
    ret
