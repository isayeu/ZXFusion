.global kernel_entry
.type kernel_entry, @function
kernel_entry:
    cli
    mov %rdi, %rbx
    mov $0x5ffff0, %rsp
    and $-16, %rsp
    mov %rbx, %rdi
    call kernel_main
1:
    hlt
    jmp 1b
