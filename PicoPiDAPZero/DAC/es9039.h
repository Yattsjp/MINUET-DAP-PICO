/*
 * ESS ES9039Q2M / ES9039SPRO driver skeleton for Pico Pi DAP Zero
 *
 * !!! NOT VERIFIED !!!
 * The ES9039 family uses a register map that is different from the
 * ES9038Q2M. The datasheets could not be obtained while writing this, so
 * every register address / value below that is marked TODO must be checked
 * against the datasheet before use. Auto detection of these chips is only
 * compiled in with -DES9039_EXPERIMENTAL=1.
 *
 * What is known (ES9039Q2M datasheet v0.2.x register list):
 *   - I2C address set by ADDR pins: 0x48 .. 0x4B (MODE pin low = I2C)
 *   - reg 74 / reg 75: channel 1 / channel 2 volume
 */
#ifndef ES9039_H
#define ES9039_H

#include "stdint.h"
#include <string>
#include "hardware/i2c.h"
#include "dac.h"

using namespace std;

class es9039 : public dac
{
public:
    enum variant
    {
        es9039q2m_variant,
        es9039spro_variant,
    };

    // ---- register map: fill in from the datasheet ----------------------
    struct regmap
    {
        uint8_t chip_id_reg;     // TODO
        uint8_t chip_id_value;   // TODO
        uint8_t system_reg;      // TODO soft reset / DAC enable
        uint8_t input_reg;       // TODO serial port: I2S, 32 bit slots, PCM input
        uint8_t input_value;     // TODO
        uint8_t filter_reg;      // TODO
        uint8_t filter_shift;    // TODO
        uint8_t filter_mask;     // TODO
        uint8_t mute_reg;        // TODO
        uint8_t mute_bit;        // TODO
        uint8_t volume_ch1_reg;  // 74 (ES9039Q2M, from the register list)
        uint8_t volume_ch2_reg;  // 75
    };

    explicit es9039(variant v = es9039q2m_variant);

    static bool detect(i2c_inst_t port, uint8_t address, variant *found);

    void set_dac_address(uint8_t address);
    void set_i2c_port(i2c_inst_t i2c_port);
    void setup();
    void mute();
    void unmute();
    void set_bit_freq(uint8_t bit, uint32_t freq);
    bool set_volume(uint8_t vol);
    uint8_t get_digital_filter_num();
    string get_digital_filter_strs(uint8_t filter_num);
    void set_digital_filter(int filter_num);
    string get_digital_filter_text_name();
    dac_type get_dac();

private:
    variant chip;
    const regmap *map;
    uint8_t dac_address = 0x48;
    i2c_inst_t dac_i2c_port = *i2c0;
    uint8_t filter_value = 0;
    static const uint8_t digital_filter_num = 0; // TODO: filter list from the datasheet
};

#endif // ES9039_H
