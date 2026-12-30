.text
.globl _start
_start:
    sub sp, sp, #288

    /* openat(AT_FDCWD, "/dev/kgsl-3d0", O_RDONLY, 0) */
    mov x0, #-100
    adr x1, path
    mov x2, #0
    mov x3, #0
    mov x8, #56
    svc #0
    mov x19, x0
    cmp x19, #0
    b.lt fail_open

    adr x20, props
    mov x21, #0
loop:
    ldr w22, [x20, x21, lsl #2]
    cbz w22, done

    /* clear 128-byte result buffer at [sp,#32] */
    add x0, sp, #32
    mov x1, #128
    bl zero_mem

    /* struct kgsl_device_getproperty at [sp,#0] (24 bytes) */
    str w22, [sp, #0]
    add x23, sp, #32
    str x23, [sp, #8]
    mov x24, #128
    str x24, [sp, #16]

    /* ioctl(fd, _IOWR(0x09, 0x02, 24)=0xC0180902, &arg) */
    mov x0, x19
    movz x1, #0x0902
    movk x1, #0xc018, lsl #16
    mov x2, sp
    mov x8, #29
    svc #0
    mov x25, x0

    /* header: u32 prop_id, u32 pad, s64 ret */
    str w22, [sp, #176]
    str x25, [sp, #184]

    /* write(1, header, 16) */
    mov x0, #1
    add x1, sp, #176
    mov x2, #16
    mov x8, #64
    svc #0
    /* write(1, result buffer, 128) */
    mov x0, #1
    add x1, sp, #32
    mov x2, #128
    mov x8, #64
    svc #0

    add x21, x21, #1
    b loop

zero_mem:
    cbz x1, 1f
    str xzr, [x0], #8
    sub x1, x1, #8
    b zero_mem
1:
    ret

done:
    mov x0, #0
    mov x8, #93
    svc #0
fail_open:
    mov x0, #1
    mov x8, #93
    svc #0

.section .rodata
.balign 8
path: .asciz "/dev/kgsl-3d0"
.balign 4
props:
    .word 0x1, 0x2, 0x4, 0x5, 0x6, 0x7, 0x8, 0x9
    .word 0xE, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18
    .word 0x19, 0x1A, 0x1B, 0x20, 0x22, 0x23, 0x24, 0x25
    .word 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D
    .word 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35
    .word 0x36, 0x38, 0
