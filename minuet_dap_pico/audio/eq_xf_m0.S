// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
//
// void eq_xfeed_m0(const XfeedM0 *q, int32_t *st, int32_t *lr, uint32_t n)
//
// Crossfeed (eq.cpp, RP2040) over n stereo frames in place, Cortex-M0+:
//   lo = b0 x + (-a1) lo1               (first-order low pass, to the other side)
//   hi = b0 x + b1 x1 + (-a1) hi1       (first-order shelf, direct)
//   L' = hiL + loR, R' = hiR + loL      (limited to -2^28 .. 2^28 - 1)
// with the same exact sums and second-order error feedback as eq_m0.S, so the
// result is bit for bit that of two eq_band_m0() bands and the mix (the test
// reference in eq.cpp), at about half the work.
//   q:  lo: b0, -a1; hi: b1, b0, -a1 (Q28, each as c >> 15, c & 0x7FFF)
//   st: per channel 8 words: lo1, lo e1, lo e2, x1, hi1, hi e1, hi e2, -

#if defined(__ARM_ARCH_6M__) // RP2040 only

    .syntax unified
    .cpu cortex-m0plus
    .thumb

.macro TERM
    ldm     r0!, {r1, r2}       // ch, cl
    asrs    r3, r7, #15         // sh
    lsls    r4, r7, #17
    lsrs    r4, r4, #17         // sl
    mov     r7, r1
    muls    r7, r3
    add     r8, r7
    muls    r1, r4
    muls    r3, r2
    adds    r5, r5, r1
    adds    r5, r5, r3
    muls    r2, r4
    add     r9, r2
.endm

.macro CARRY
    asrs    r7, r5, #15
    add     r8, r7
    lsls    r5, r5, #17
    lsrs    r5, r5, #17
.endm

.macro CLEAR
    movs    r5, #0
    mov     r8, r5
    mov     r9, r5
.endm

// result into r2 and the state word Y; remainders at E1, E2
.macro FINAL Y, E1, E2
    mov     r1, r9
    lsrs    r2, r1, #15
    adds    r5, r5, r2
    lsls    r1, r1, #17
    lsrs    r1, r1, #17
    ldr     r2, [r6, #\E1]
    ldr     r3, [r6, #\E2]
    str     r2, [r6, #\E2]      // e2 = e1
    adds    r1, r1, r2
    adds    r1, r1, r2
    subs    r1, r1, r3          // lf = (l & 0x7FFF) + 2 e1 - e2
    asrs    r2, r1, #15
    adds    r5, r5, r2
    CARRY
    lsls    r1, r1, #17
    lsrs    r1, r1, #17
    mov     r2, r8
    asrs    r3, r2, #26
    adds    r3, r3, #1
    cmp     r3, #1
    bhi     3f
    lsls    r2, r2, #2
    lsrs    r3, r5, #13
    adds    r2, r2, r3          // y = h * 4 + (m >> 13)
    lsls    r3, r5, #19
    lsrs    r3, r3, #4
    orrs    r3, r1
    str     r3, [r6, #\E1]
    b       4f
3:
    movs    r3, #0
    str     r3, [r6, #\E1]
    str     r3, [r6, #\E2]
    movs    r3, #1
    lsls    r3, r3, #28
    subs    r3, r3, #1
    cmp     r2, #0
    bgt     5f
    rsbs    r3, r3, #0
5:
    mov     r2, r3
4:
    str     r2, [r6, #\Y]
.endm

// one channel: sample at [r10 + OFF], state at r6
.macro CHAN OFF
    CLEAR
    mov     r7, r10
    ldr     r7, [r7, #\OFF]
    TERM                        // lo: b0 x
    ldr     r7, [r6, #0]
    TERM                        // lo: -a1 lo1
    FINAL   0, 4, 8
    CLEAR
    ldr     r7, [r6, #12]
    TERM                        // hi: b1 x1
    mov     r7, r10
    ldr     r7, [r7, #\OFF]
    str     r7, [r6, #12]       // x1 = x
    TERM                        // hi: b0 x
    CARRY
    ldr     r7, [r6, #16]
    TERM                        // hi: -a1 hi1
    FINAL   16, 20, 24
    subs    r0, #40
.endm

// r1 = clip(r1) to -2^28 .. 2^28 - 1
.macro CLIP
    asrs    r3, r1, #28
    adds    r3, r3, #1
    cmp     r3, #1
    bls     6f
    movs    r3, #1
    lsls    r3, r3, #28
    cmp     r1, #0
    blt     7f
    subs    r1, r3, #1
    b       6f
7:
    rsbs    r1, r3, #0
6:
.endm

    .section .time_critical.eq_xfeed_m0, "ax"
    .global eq_xfeed_m0
    .type eq_xfeed_m0, %function
    .thumb_func
eq_xfeed_m0:
    push    {r4-r7, lr}
    mov     r4, r8
    mov     r5, r9
    mov     r6, r10
    mov     r7, r11
    push    {r4-r7}
    lsls    r3, r3, #3
    adds    r3, r2, r3
    mov     r11, r3             // end of lr
    mov     r10, r2             // lr
    mov     r6, r1              // st (left)
    cmp     r2, r3
    bne     1f
    b       9f
1:
    CHAN    0
    adds    r6, #32
    CHAN    4
    subs    r6, #32
    ldr     r1, [r6, #16]       // hi L
    ldr     r2, [r6, #32]       // lo R
    adds    r1, r1, r2
    CLIP
    mov     r2, r10
    str     r1, [r2, #0]
    ldr     r1, [r6, #48]       // hi R
    ldr     r2, [r6, #0]        // lo L
    adds    r1, r1, r2
    CLIP
    mov     r2, r10
    str     r1, [r2, #4]
    adds    r2, #8
    mov     r10, r2
    cmp     r2, r11
    beq     9f
    b       1b
9:
    pop     {r4-r7}
    mov     r8, r4
    mov     r9, r5
    mov     r10, r6
    mov     r11, r7
    pop     {r4-r7, pc}
    .size eq_xfeed_m0, . - eq_xfeed_m0

#endif
