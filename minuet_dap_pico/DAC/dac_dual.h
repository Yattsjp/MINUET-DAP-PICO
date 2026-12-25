// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * dac_dual : two identical DACs used as dual mono
 * (first chip = left channel, second chip = right channel).
 * Every call is forwarded to both chips.
 */
#pragma once

#include "hardware/i2c.h"
#include "dac.h"

class dac_dual : public dac
{
public:
    dac_dual(dac *left, dac *right) : l(left), r(right) {}
    ~dac_dual() override
    {
        delete l;
        delete r;
    }

    void set_dac_address(uint8_t address) override { (void)address; }
    void set_i2c_port(i2c_inst_t i2c_port) override
    {
        l->set_i2c_port(i2c_port);
        r->set_i2c_port(i2c_port);
    }
    void setup() override
    {
        l->setup();
        r->setup();
        l->set_mono(0);
        r->set_mono(1);
    }
    void mute() override
    {
        l->mute();
        r->mute();
    }
    void unmute() override
    {
        l->unmute();
        r->unmute();
    }
    void set_bit_freq(uint8_t bit, uint32_t freq) override
    {
        l->set_bit_freq(bit, freq);
        r->set_bit_freq(bit, freq);
    }
    bool set_volume(uint8_t vol) override
    {
        bool a = l->set_volume(vol);
        bool b = r->set_volume(vol);
        return a && b;
    }
    uint8_t get_digital_filter_num() override { return l->get_digital_filter_num(); }
    string get_digital_filter_strs(uint8_t filter_num) override { return l->get_digital_filter_strs(filter_num); }
    void set_digital_filter(int digital_filter) override
    {
        l->set_digital_filter(digital_filter);
        r->set_digital_filter(digital_filter);
    }
    string get_digital_filter_text_name() override { return l->get_digital_filter_text_name(); }
    dac_type get_dac() override { return l->get_dac(); }

    bool set_mono(int ch) override { (void)ch; return true; }
    bool can_mono() override { return true; }
    int get_param_num() override { return l->get_param_num(); }
    string get_param_name(int i) override { return l->get_param_name(i); }
    int get_param_min(int i) override { return l->get_param_min(i); }
    int get_param_max(int i) override { return l->get_param_max(i); }
    int get_param_default(int i) override { return l->get_param_default(i); }
    void set_param(int i, int value) override
    {
        l->set_param(i, value);
        if (!l->param_first_chip_only(i)) // e.g. only one I2S master
        {
            r->set_param(i, value);
        }
    }
    int get_param_left_of(int i) override { return l->get_param_left_of(i); }
    string get_param_note(int i) override { return l->get_param_note(i); }
    int get_param_order(int pos) override { return l->get_param_order(pos); }
    bool bck_lrck_from_dac() override { return l->bck_lrck_from_dac(); }

    string get_param_value_str(int i, int value) override { return l->get_param_value_str(i, value); }
    void after_clock_change() override
    {
        l->after_clock_change();
        r->after_clock_change();
    }

private:
    dac *l;
    dac *r;
};
