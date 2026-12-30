// SPDX-License-Identifier: BSD-2-Clause
// AArch64 raw Image entry, MMU off. Keep x0 (bootloader FDT) intact.
// Built with as --defsym XSIZE=<full XNUP length>, padded to 512 bytes.
.text
.equ FD, 0xa7100000
.equ FSIZE, 0x300000
.equ DEST, 0xf0000000
.equ TOTAL, 512 + FSIZE + XSIZE
.if (XSIZE < 48) || (XSIZE & 15) || (XSIZE > 0x3800000)
.error "XNUP does not fit in Metroid RAM window"
.endif
head:
    adr x1, firmware
    b start
    .quad 0, TOTAL, 2  // offset 0, full size, LE 4K near DRAM base
    .quad 0, 0, 0
    .ascii "ARMd"
    .word 0
start:
    adr x9, head
    ldr x10, =TOTAL
    ldr x11, [x9, #16]
    cmp x10, x11
    b.ne stop
    adds x10, x9, x10
    b.cs stop
    mov x12, #FD
    mov x13, #DEST
    ldr x14, =XSIZE
    add x15, x12, #FSIZE
    add x16, x13, x14
    // Reject overlaps before writing. The upper end is exclusive.
    cmp x9, x15
    b.hs 1f
    cmp x10, x12
    b.hi stop
1:  cmp x9, x16
    b.hs 2f
    cmp x10, x13
    b.hi stop
2:  cbz x0, 4f
    // Conservatively protect a 2 MiB window starting at the input FDT.
    adds x17, x0, #0x200000
    b.cs stop
    cmp x0, x15
    b.hs 3f
    cmp x17, x12
    b.hi stop
3:  cmp x0, x16
    b.hs 4f
    cmp x17, x13
    b.hi stop
4:  add x4, x1, #FSIZE
    ldr w2, [x4]
    ldr w3, =0x50554e58
    cmp w2, w3
    b.ne stop
    ldr w2, [x4, #4]
    add x2, x2, #8
    cmp x2, x14
    b.ne stop
    ldr w2, [x4, #24]
    add x2, x2, #32
    cmp x2, x14
    b.ne stop
    mov x5, x13
    mov x6, x14
    bl copy
    mov x4, x1
    mov x5, x12
    mov x6, #FSIZE
    bl copy
    dsb sy
    ic iallu
    dsb sy
    isb
    mov x5, x12
    br x5
copy:
    ldp x2, x3, [x4], #16
    stp x2, x3, [x5], #16
    subs x6, x6, #16
    b.ne copy
    ret
stop:
    wfe
    b stop
    .ltorg
    .org 512,0
firmware:
