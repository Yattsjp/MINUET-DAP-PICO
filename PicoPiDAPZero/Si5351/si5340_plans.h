/*
 * Si5340 frequency plans (empty until generated for the board).
 *
 * In ClockBuilder Pro: one project per sample rate (44.1 / 48 / 88.2 / 96 /
 * 176.4 / 192 kHz) with MCLK, BCK (= 64 fs) and LRCK (= fs) on the outputs
 * that are wired to the DAC; Export -> Register File -> "C Code Header File".
 * Each export contains an array of {address, value} with the pre- and
 * post-amble included. Copy the arrays here and list them in si5340_plans[].
 */
#pragma once

#include <stdint.h>

// ClockBuilder Pro exports mark where a delay is needed (after the preamble,
// 300 ms) with a comment: put {SI5340_DELAY, 30} there (value x 10 ms).
#define SI5340_DELAY 0xFFFF

typedef struct
{
    uint16_t address;
    uint8_t value;
} si5340_reg_t;

typedef struct
{
    uint32_t sample_rate;
    const si5340_reg_t *regs;
    uint32_t count;
} si5340_plan_t;

// example:
// static const si5340_reg_t plan_44100[] = { {0x0B24, 0xC0}, ... };
// static const si5340_plan_t si5340_plans[] = { {44100, plan_44100, sizeof(plan_44100) / sizeof(plan_44100[0])}, ... };

static const si5340_plan_t si5340_plans[] = {
    {0, 0, 0}, // placeholder, no plan yet
};
