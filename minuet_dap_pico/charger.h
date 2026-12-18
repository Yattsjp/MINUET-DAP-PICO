// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Charge control of the MINUET DAP PICO (Si5351A) board: a PCA9536 I2C
 * GPIO expander (0x41) on the on-board I2C bus (MINUET_PIN_CLK_SDA / SCL, the bus of the
 * Si5351A):
 *
 *   IO0  out  CHG_DIS   H = charging stopped (charger CE), L = may charge
 *   IO1  ---  DAC_MUTE  spare, left as an input (Hi-Z)
 *   IO2  in   PGOOD_N   L = powered from USB
 *   IO3  in   CHG_N     L = charging; toggling at about 2 Hz = charge timer fault
 *
 * Only core0 uses the bus (the Si5351A is set up from core0 as well).
 * Without the expander (the original Model B, the standard board) nothing
 * is shown and nothing happens.
 */
#pragma once

#include <stdint.h>

enum ChargeState
{
    charge_none = 0,     // no charge control on this board
    charge_battery,      // no USB power
    charge_charging,     // USB power, charging
    charge_idle,         // USB power, not charging: done, or stopped by the charger
                         // (CHG_N high alone does not mean a full battery)
    charge_held,         // USB power, charging stopped while playing
    charge_fault,        // charge timer fault (CHG_N keeps toggling)
    charge_unknown,      // the expander does not answer (I2C failed 3 times)
};

// true when the state says the board runs from USB
static inline bool charge_on_usb(uint8_t s)
{
    return (s == charge_charging) || (s == charge_idle) || (s == charge_held) || (s == charge_fault);
}

extern bool charger_present;                // PCA9536 found at start-up
extern volatile uint8_t charger_state;      // ChargeState, for the display (core1)
extern bool charge_while_playing_off;       // setting: no charging while playing
extern volatile bool charger_release_request; // core1: charging allowed again (before a reset)

// core0, at start-up on a Model B type board, before the Si5351A is set up
// (the on-board bus must be open)
void charger_init();
// is a PCA9536 on the on-board bus? (3 tries, 10 ms apart)
bool charger_probe();
// core0, often (it reads the expander every 125 ms)
void charger_service();
