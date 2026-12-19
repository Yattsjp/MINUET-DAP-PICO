// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
//
// void eq_band_m0(const Biquad *q, int32_t *st6, int32_t *p, uint32_t n)
//
// One equalizer band (eq.cpp, RP2040) over n frames of one channel (p has a
// stride of 2 words), Cortex-M0+. The same arithmetic as band_m0() in
// eq.cpp, which is the reference for the tests:
//   q:   c[10] = b2, b1, b0, -a2, -a1 (Q28), each as c >> 15, c & 0x7FFF;
//        then sh (b scaled by 2^-sh, output scaled back)
//   st6: x1, x2, y1, y2, e1, e2
// Each product is taken as four 15-bit partial products, summed exactly in
// h (x 2^30, r8), m (x 2^15, r5) and l (x 1, r9). The remainder of the
// result (Q28) comes back as 2 e1 - e2 (second-order error feedback).
// About 150 cycles per frame.

#if defined(__ARM_ARCH_6M__) // RP2040 only

    .syntax unified
    .cpu cortex-m0plus
    .thumb

// sample in r7; uses r1-r4, r7; c pointer r0 advances by 8
.macro TERM
    ldm     r0!, {r1, r2}       // ch, cl
    asrs    r3, r7, #15         // sh
    lsls    r4, r7, #17
    lsrs    r4, r4, #17         // sl
    mov     r7, r1
    muls    r7, r3              // ch * sh
    add     r8, r7
    muls    r1, r4              // ch * sl
    muls    r3, r2              // cl * sh
    adds    r5, r5, r1
    adds    r5, r5, r3
    muls    r2, r4              // cl * sl
    add     r9, r2
.endm

// h += m >> 15, m &= 0x7FFF
.macro CARRY
    asrs    r7, r5, #15
    add     r8, r7
    lsls    r5, r5, #17
    lsrs    r5, r5, #17
.endm

    .section .time_critical.eq_band_m0, "ax"
    .global eq_band_m0
    .type eq_band_m0, %function
    .thumb_func
eq_band_m0:
    push    {r4-r7, lr}
    mov     r4, r8
    mov     r5, r9
    mov     r6, r10
    mov     r7, r11
    push    {r4-r7}
    lsls    r3, r3, #3
    adds    r3, r2, r3
    mov     r11, r3             // end of p
    mov     r10, r2             // p
    mov     r6, r1              // st6
    cmp     r2, r3
    bne     1f
    b       9f
1:
    movs    r5, #0
    mov     r8, r5
    mov     r9, r5
    ldr     r7, [r6, #4]        // b2 * x2
    TERM
    ldr     r7, [r6, #0]        // b1 * x1; x2 = x1
    str     r7, [r6, #4]
    TERM
    CARRY
    mov     r7, r10             // b0 * x; x1 = x
    ldr     r7, [r7]
    str     r7, [r6, #0]
    TERM
    ldr     r7, [r6, #12]       // -a2 * y2
    TERM
    CARRY
    mov     r1, r9              // l: carry its top, the rest with the feedback
    lsrs    r2, r1, #15
    adds    r5, r5, r2
    lsls    r1, r1, #17
    lsrs    r1, r1, #17
    ldr     r2, [r6, #16]       // e1
    ldr     r3, [r6, #20]       // e2
    str     r2, [r6, #20]       // e2 = e1
    adds    r1, r1, r2
    adds    r1, r1, r2
    subs    r1, r1, r3          // lf = (l & 0x7FFF) + 2 e1 - e2
    mov     r12, r1
    movs    r1, #0
    mov     r9, r1
    ldr     r7, [r6, #8]        // -a1 * y1; y2 = y1
    str     r7, [r6, #12]
    TERM
    mov     r1, r12
    add     r1, r9              // lf += l
    asrs    r2, r1, #15
    adds    r5, r5, r2
    CARRY
    lsls    r1, r1, #17
    lsrs    r1, r1, #17         // lf & 0x7FFF
    mov     r2, r8              // h in -2^26 .. 2^26 - 1?
    asrs    r3, r2, #26
    adds    r3, r3, #1
    cmp     r3, #1
    bhi     3f
    lsls    r2, r2, #2
    lsrs    r3, r5, #13
    adds    r2, r2, r3          // y = h * 4 + (m >> 13)
    lsls    r3, r5, #19
    lsrs    r3, r3, #4
    orrs    r3, r1              // e1 = (m & 0x1FFF) << 15 | lf & 0x7FFF
    str     r3, [r6, #16]
    b       4f
3:
    movs    r3, #0              // out of range: y = +-LIMIT, e1 = e2 = 0
    str     r3, [r6, #16]
    str     r3, [r6, #20]
    movs    r3, #1
    lsls    r3, r3, #28
    subs    r3, r3, #1
    cmp     r2, #0
    bgt     5f
    rsbs    r3, r3, #0
5:
    mov     r2, r3
4:
    str     r2, [r6, #8]        // y1 = y
    ldr     r3, [r0]            // sh (r0 is at q + 40)
    subs    r0, #40
    lsls    r2, r2, r3          // y << sh, kept in -2^28 .. 2^28 - 1
    asrs    r3, r2, #28
    adds    r3, r3, #1
    cmp     r3, #1
    bls     6f
    movs    r3, #1
    lsls    r3, r3, #28
    cmp     r2, #0
    blt     7f
    subs    r3, r3, #1          // 2^28 - 1
    mov     r2, r3
    b       6f
7:
    rsbs    r2, r3, #0          // -2^28
6:
    mov     r3, r10
    str     r2, [r3]
    adds    r3, #8
    mov     r10, r3
    cmp     r3, r11
    beq     9f
    b       1b
9:
    pop     {r4-r7}
    mov     r8, r4
    mov     r9, r5
    mov     r10, r6
    mov     r11, r7
    pop     {r4-r7, pc}
    .size eq_band_m0, . - eq_band_m0

#endif
