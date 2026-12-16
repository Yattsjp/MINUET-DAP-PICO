// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
//
// void ups_fir_dot2(const int32_t *a, const int32_t *b, const int32_t *c, int k, int32_t *out)
//
// Inner loop of the FIR halfband (upsampler.cpp) for both channels at
// once, Cortex-M0+. a and b hold stereo frames (L, R), c the coefficient
// pairs (Q21, Q15). For each channel:
//   p = a[j] + b[j]                          (two samples of a symmetric pair)
//   acc_h += (p >> 15) * c[2j]               (Q21 coefficient)
//   acc_l += (p & 0x7FFF) * c[2j + 1]        (Q15 coefficient)
//   out = (acc_h >> 6) + ((((acc_h & 63) << 9) + acc_l + (1 << 14)) >> 15)
// k > 0. About 28 cycles per pair of taps (14 per channel).

    .syntax unified
    .cpu cortex-m0plus
    .thumb

    .section .time_critical.ups_fir_dot2, "ax"
    .global ups_fir_dot2
    .type ups_fir_dot2, %function
    .thumb_func
ups_fir_dot2:
    push    {r4-r7, lr}
    mov     r4, r8
    mov     r5, r9
    mov     r6, r10
    mov     r7, r11
    push    {r4-r7}
    lsls    r3, r3, #3
    adds    r3, r0, r3
    mov     r12, r3             // end of a
    movs    r3, #0
    mov     r8, r3              // acc_h left
    mov     r9, r3              // acc_l left
    mov     r10, r3             // acc_h right
    mov     r11, r3             // acc_l right
1:
    ldm     r0!, {r4, r5}       // a: L, R
    ldm     r1!, {r6, r7}       // b: L, R
    adds    r4, r4, r6          // p left
    adds    r5, r5, r7          // p right
    ldm     r2!, {r6, r7}       // Q21, Q15
    lsls    r3, r4, #17
    lsrs    r3, r3, #17
    muls    r3, r7
    add     r9, r3
    asrs    r4, r4, #15
    muls    r4, r6
    add     r8, r4
    lsls    r3, r5, #17
    lsrs    r3, r3, #17
    muls    r3, r7
    add     r11, r3
    asrs    r5, r5, #15
    muls    r5, r6
    add     r10, r5
    cmp     r0, r12
    bne     1b

    ldr     r2, [sp, #36]       // out (5th argument, above the 9 saved words)
    mov     r4, r8
    mov     r5, r9
    bl      combine
    str     r4, [r2, #0]
    mov     r4, r10
    mov     r5, r11
    bl      combine
    str     r4, [r2, #4]

    pop     {r4-r7}
    mov     r8, r4
    mov     r9, r5
    mov     r10, r6
    mov     r11, r7
    pop     {r4-r7, pc}

// r4 = (r4 >> 6) + ((((r4 & 63) << 9) + r5 + (1 << 14)) >> 15); uses r6
combine:
    lsls    r6, r4, #26
    lsrs    r6, r6, #17
    adds    r5, r5, r6
    movs    r6, #1
    lsls    r6, r6, #14
    adds    r5, r5, r6
    asrs    r5, r5, #15
    asrs    r4, r4, #6
    adds    r4, r4, r5
    bx      lr
    .size ups_fir_dot2, . - ups_fir_dot2
