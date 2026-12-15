#include "si5340.h"
#include "si5340_plans.h"
#include "pico/stdlib.h"
#include "pico_i2c.h"

static uint8_t current_page = 0xFF;

static int write16(i2c_inst_t port, uint8_t address, uint16_t reg, uint8_t value)
{
    uint8_t page = reg >> 8;
    if (page != current_page)
    {
        if (write_i2c(port, address, 0x01, page) < 0)
        {
            return -1;
        }
        current_page = page;
    }
    return write_i2c(port, address, (uint8_t)(reg & 0xFF), value);
}

static int read16(i2c_inst_t port, uint8_t address, uint16_t reg, uint8_t *value)
{
    uint8_t page = reg >> 8;
    if (page != current_page)
    {
        if (write_i2c(port, address, 0x01, page) < 0)
        {
            return -1;
        }
        current_page = page;
    }
    return read_i2c(port, address, (uint8_t)(reg & 0xFF), value);
}

bool si5340_detect(i2c_inst_t port, uint8_t address)
{
    current_page = 0xFF; // unknown after reset
    uint8_t lo = 0, hi = 0;
    if (read16(port, address, 0x0002, &lo) < 0 || read16(port, address, 0x0003, &hi) < 0)
    {
        return false;
    }
    return (lo == 0x40) && (hi == 0x53); // PN_BASE = 0x5340
}

bool si5340_has_plans(void)
{
    for (const si5340_plan_t &p : si5340_plans)
    {
        if (p.count > 0)
        {
            return true;
        }
    }
    return false;
}

bool si5340_set_rate(i2c_inst_t port, uint8_t address, uint32_t sample_rate)
{
    for (const si5340_plan_t &p : si5340_plans)
    {
        if ((p.count > 0) && (p.sample_rate == sample_rate))
        {
            current_page = 0xFF;
            for (uint32_t i = 0; i < p.count; i++)
            {
                if (p.regs[i].address == SI5340_DELAY)
                {
                    sleep_ms(p.regs[i].value * 10u); // delay entry (10 ms units)
                    continue;
                }
                write16(port, address, p.regs[i].address, p.regs[i].value);
            }
            return true;
        }
    }
    return false;
}
