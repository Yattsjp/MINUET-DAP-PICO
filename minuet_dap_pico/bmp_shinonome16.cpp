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

#include "bmp_shinonome16.h"
#include "shinonome16_utf.h"

int shinonome16_lookup(uint32_t code)
{
    int left = 0;
    int right = sizeof(__font_index__) / sizeof(unsigned short) - 1;
    while (left <= right)
    {
        int mid = (left + right) / 2;
        if (__font_index__[mid] == code)
        {
            return mid;
        }
        else if (__font_index__[mid] < code)
        {
            left = mid + 1;
        }
        else
        {
            right = mid - 1;
        }
    }
    return -1;
}

const unsigned char *shinonome16_bitmap(int index)
{
    return &__font_bitmap__[32 * index];
}

bool shinonome16_wide(int index)
{
    return __font_widths__[index] != 8;
}

uint16_t shinonome16_code(int index)
{
    return (uint16_t)__font_index__[index];
}
