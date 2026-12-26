.global kernel_entry
.type kernel_entry, @function
kernel_entry:
    cli
    mov %rdi, %rbx
    mov $0x7ffff0, %rsp
    and $-16, %rsp
    /* KERNEL.BIN does not contain the NOLOAD BSS. Firmware may leave old
       process, device and console state here, especially after a reset. */
    cld
    lea _bss_start(%rip), %rdi
    lea _bss_end(%rip), %rcx
    sub %rdi, %rcx
    xor %eax, %eax
    rep stosb
    call stack_guard_init
    mov %rbx, %rdi
    call kernel_main
1:
    hlt
    jmp 1b
