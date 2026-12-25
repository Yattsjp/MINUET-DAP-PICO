 /* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 nzc21489
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include "i2c_devices.h"
#include "es9038q2m.h"
#include "es9039.h"
#include "ak4191.h"
#include "ak449x.h"
#include "bd34301.h"
#include "si5340.h"
#include "pico_i2c.h"
#include "version_minuet_dap_pico.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "pico/binary_info.h"

string dac_data_string[12] = {
    "",
    "        " FW_NAME, // " Model B" added at start-up
    "            I2S DAC",
    "",
    version_minuet_dap_pico,
    "",
    "",
    "",
    "", // I2C_DAC : Address
    "", // Si5351A : Address
    "", // MachXO2 : Address
    ""  // Other : Address (Address ...)
};

bool mach_xo2 = false;

// address of a second DAC of the same type (dual mono), 0 = none
uint8_t i2c_dac_second_address = 0;

// Si5340 clock generator (0 = not found)
uint8_t si5340_address = 0;
i2c_inst_t si5340_port;

// The first DAC found is used. A second chip of the same type at another
// address is remembered for dual mono. Returns true for the first one.
static bool register_dac(uint8_t *i2c_device_data, uint8_t type, uint8_t address)
{
    if (i2c_device_data[1] == 0)
    {
        i2c_device_data[1] = type;
        i2c_device_data[2] = address;
        return true;
    }
    if ((i2c_device_data[1] == type) && (i2c_device_data[2] != address) && (i2c_dac_second_address == 0))
    {
        i2c_dac_second_address = address;
    }
    return false;
}

// set while the on-board bus of a Model B type board is scanned
bool i2c_scan_onboard = false;

void get_i2c_devices(i2c_inst_t i2c_port, uint8_t* i2c_device_data, bool i2c_bus_internal)
{
    if (mach_xo2)
    {
        return;
    }
    
    vector<uint8_t> i2c_devices = i2c_bus_scan(i2c_port);

    for (int i = 0; i < 3; i++)
    {
        i2c_device_data[i] = 0;
    }
    i2c_dac_second_address = 0;
    ak4191::ex_num = 0;

    bool device_other = false;
    char str_addr_hex[24];

    for (int i = 0; i < i2c_devices.size(); i++)
    {
        if (i2c_devices[i] == 0x60) // Si5351A
        {

            i2c_device_data[0] = 1;

            if (i2c_bus_internal)
            {
                dac_data_string[9] = "    Si5351A Internal : ";
            }
            else
            {
                dac_data_string[9] = "    Si5351A External : ";
            }
            sprintf(str_addr_hex, "0x%x", i2c_devices[i]);
            dac_data_string[9] += str_addr_hex;
        }
        else if ((i2c_devices[i] >= SI5340_ADDR_MIN) && (i2c_devices[i] <= SI5340_ADDR_MAX) &&
                 si5340_detect(i2c_port, i2c_devices[i])) // Si5340
        {
            si5340_address = i2c_devices[i];
            si5340_port = i2c_port;
            dac_data_string[9] = "      Si5340 : ";
            sprintf(str_addr_hex, "0x%x", i2c_devices[i]);
            dac_data_string[9] += str_addr_hex;
        }
        else if (i2c_devices[i] >= 0x10 && i2c_devices[i] <= 0x13) // AK449X
        {
            uint8_t c2 = 0; // Control 2 as found (shown on the info screen)
            read_i2c(i2c_port, i2c_devices[i], 0x01, &c2);
            if (ak4191::is_ak4499ex(i2c_port, i2c_devices[i]))
            {
                // set up by the AK4191 in front of it (ak4191.cpp)
                if (ak4191::ex_num < 2)
                {
                    ak4191::ex_address[ak4191::ex_num++] = i2c_devices[i];
                }
                continue;
            }
            if (ak4191::detect(i2c_port, i2c_devices[i]))
            {
                if (register_dac(i2c_device_data, dac_ak4191, i2c_devices[i]))
                {
                    dac_data_string[2] = "             AK4191";
                    dac_data_string[8] = "         AK4191 : ";
                }
            }
            else if (register_dac(i2c_device_data, dac_ak449x, i2c_devices[i]))
            {
                dac_data_string[2] = ak449x::is_ak4499(i2c_port, i2c_devices[i]) ? "             AK4499" : "             AK449X";
                dac_data_string[8] = "         AK449X : ";
            }

            sprintf(str_addr_hex, "0x%x(%02x) ", i2c_devices[i], c2);
            dac_data_string[8] += str_addr_hex;
        }
        else if (i2c_devices[i] >= 0x1C && i2c_devices[i] <= 0x1F) // BD34352 / BD34301
        {
            // the same addresses: the Chip Version register (01h) of the
            // BD34301 reads 01h; the value is shown for the BD34352 as well
            uint8_t ver = 0;
            bool ver_ok = (read_i2c(i2c_port, i2c_devices[i], 0x01, &ver) == 1);
            bool bd34301_found = ver_ok && (ver == BD34301_CHIP_VERSION);
            if (register_dac(i2c_device_data, bd34301_found ? dac_bd34301 : dac_bd34352, i2c_devices[i]))
            {
                dac_data_string[2] = bd34301_found ? "             BD34301" : "             BD34352";
                dac_data_string[8] = bd34301_found ? "         BD34301 : " : "         BD34352 : ";
            }
            if (ver_ok)
            {
                sprintf(str_addr_hex, "v%02x ", ver);
                dac_data_string[8] += str_addr_hex;
            }

            sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
            dac_data_string[8] += str_addr_hex;
        }
        else if (i2c_devices[i] >= 0x4c && i2c_devices[i] <= 0x4f) // PCM512X or PCM1795 or CS4398
        {
            uint8_t data_tmp;
            read_i2c(i2c_port, i2c_devices[i], 1, &data_tmp);
            data_tmp  = (data_tmp >> 3);
            if (data_tmp == 0b01110)
            {
                if (register_dac(i2c_device_data, dac_cs4398, i2c_devices[i]))
                {
                    dac_data_string[2] = "             CS4398";
                    dac_data_string[8] = "         CS4398 : ";
                }

                sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
                dac_data_string[8] += str_addr_hex;
            }
            else
            {
                read_i2c(i2c_port, i2c_devices[i], 16, &data_tmp);
                if (data_tmp == 0xff)
                {
                    if (register_dac(i2c_device_data, dac_pcm1795, i2c_devices[i]))
                    {
                        dac_data_string[2] = "             PCM1795";
                        dac_data_string[8] = "         PCM1795 : ";
                    }

                    sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
                    dac_data_string[8] += str_addr_hex;
                }
                else
                {
                    if (i2c_devices[i] == 0x4D)
                    {
                        if (register_dac(i2c_device_data, dac_DacPlusPro, i2c_devices[i]))
                        {
                            dac_data_string[2] = "           DacPlusPro";
                            dac_data_string[8] = "         PCM512X : ";
                        }

                        sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
                        dac_data_string[8] += str_addr_hex;
                    }
                    else
                    {
                        if (register_dac(i2c_device_data, dac_pcm512x, i2c_devices[i]))
                        {
                            dac_data_string[2] = "             PCM512X";
                            dac_data_string[8] = "          PCM512X : ";
                        }

                        sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
                        dac_data_string[8] += str_addr_hex;
                    }
                }
            }
            
        }
        else if (i2c_devices[i] >= 0x48 && i2c_devices[i] <= 0x4B) // ESS SABRE
        {
            es9039::variant es9039_found;
            uint8_t reg64 = 0;
            if (es9039::detect(i2c_port, i2c_devices[i], &es9039_found)) // chip id in reg 225
            {
                bool spro = (es9039_found == es9039::es9039spro_variant);
                if (register_dac(i2c_device_data, spro ? dac_es9039spro : dac_es9039q2m, i2c_devices[i]))
                {
                    dac_data_string[2] = spro ? "           ES9039SPRO" : "           ES9039Q2M";
                    dac_data_string[8] = spro ? "      ES9039SPRO : " : "       ES9039Q2M : ";
                }
                sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
                dac_data_string[8] += str_addr_hex;
            }
            else if ((read_i2c(i2c_port, i2c_devices[i], 64, &reg64) >= 0) &&
                     ((reg64 >> 2) == ES9038Q2M_CHIP_ID) && (i2c_devices[i] <= 0x49))
            {
                if (register_dac(i2c_device_data, dac_es9038q2m, i2c_devices[i]))
                {
                    dac_data_string[2] = "           ES9038Q2M";
                    dac_data_string[8] = "       ES9038Q2M : ";
                }
                sprintf(str_addr_hex, "0x%x ", i2c_devices[i]);
                dac_data_string[8] += str_addr_hex;
            }
            else
            {
                // unknown ESS chip: show the id register so it can be identified
                if (!device_other)
                {
                    device_other = true;
                    dac_data_string[11] = "     Other :";
                }
                sprintf(str_addr_hex, " 0x%x(id%02x)", i2c_devices[i], reg64);
                dac_data_string[11] += str_addr_hex;
            }
        }
        else if ((i2c_devices[i] == 0x41) && i2c_scan_onboard)
        {
            // the charge control (PCA9536) of the MINUET DAP PICO board, not an
            // FPGA: a MachXO2 board sits on the DAC bus (charger.cpp)
        }
        else if (i2c_devices[i] == 0x40 || i2c_devices[i] == 0x41 || i2c_devices[i] == 0x43) // MachXO2
        {
            if (!mach_xo2)
            {
                mach_xo2 = true;
                dac_data_string[10] = "   MachXO2 :";
            }
            dac_data_string[10] += " ";
            sprintf(str_addr_hex, "0x%x", i2c_devices[i]);
            dac_data_string[10] += str_addr_hex;
        }
        else
        {
            if (!device_other)
            {
                device_other = true;
                dac_data_string[11] = "     Other :";
            }
            dac_data_string[11] += " ";
            sprintf(str_addr_hex, "0x%x", i2c_devices[i]);
            dac_data_string[11] += str_addr_hex;
        }
    }

    // the AK4499EX behind an AK4191, when it is set up over I2C
    if (ak4191::ex_num > 0)
    {
        if (i2c_device_data[1] == dac_ak4191)
        {
            dac_data_string[2] = "       AK4191 + AK4499EX";
        }
        else if (i2c_device_data[1] == 0) // no AK4191 (yet)
        {
            dac_data_string[8] = "       AK4499EX : ";
        }
        for (int i = 0; i < ak4191::ex_num; i++)
        {
            sprintf(str_addr_hex, "EX:0x%x ", ak4191::ex_address[i]);
            dac_data_string[8] += str_addr_hex;
        }
    }
}
