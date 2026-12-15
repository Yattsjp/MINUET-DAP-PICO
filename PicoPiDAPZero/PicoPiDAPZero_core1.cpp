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

#include "PicoPiDAPZero.h"
#include "pico/multicore.h"
#include "hardware/adc.h"
#include "hardware/pwm.h"
#include "pico/bootrom.h"
#include "i2c_devices.h"

FATFS FatFs;
FIL Fil;

vector<string> files;
vector<string> dirs;

uint32_t stack_core1[stack_core1_size];

recursive_mutex_t track_mutex; // initialised at the top of main()
volatile int8_t status_bar_left_request = -1;

dac *dac1 = NULL;

getDirectoryList *get_directory_list;

volatile bool key_interrupt = false;

string home_string[4] = {
    "Explorer",
    "USB-DAC",
    "DAC",
    "System"};

int x_jpeg = 0;
int y_jpeg = 0;

uint16_t x_tft = 0;
uint16_t y_tft = 0;

uint16_t tft_written_check[2] = {0, 0};
bool tft_start = true;

double jpeg_scale_factor = 0.0;

volatile bool home_screen_mode = true;
volatile uint8_t player_mode = 0; //0:explorer, 1:System
enum player_mode_type
{
    player_explorer = 0,
    usb_dac = 1,
    dac = 2,
    player_system = 3
};

volatile uint16_t player_select = 0;
volatile uint16_t explorer_select = 0;

#define time_long 400          // long press after 400 ms (was 500)
#define time_long_interval 70 // repeat every 70 ms (was 100)
volatile uint32_t time_hold = 0;
volatile uint32_t time_hold_multi = 0;

volatile uint8_t key_num = 100;
volatile bool key_long = false;
volatile uint64_t key_count = 100;
volatile bool key_long_pre = false;
volatile uint8_t key_num_pre = 0;

volatile uint16_t dir_start = 0;
volatile uint16_t dir_selected = 0;

volatile bool music_playing = 0;
volatile bool music_playing_pre = 0;

unsigned int duration;

volatile int play_start;
volatile uint32_t play_update;

volatile bool play_time_update = false;

volatile bool player_screen_mode = false;

volatile uint8_t volume = 40;

volatile bool get_dir_name_list = false;
volatile bool get_is_dir = false;
volatile bool file_update = false;

volatile bool pico_tag_wait = false;

volatile bool digital_filter_write = false;
volatile bool digital_filter_read = false;

string music_path = "";
vector<string> musics;
uint16_t music_select = 65534;

volatile bool player_screen_update = false;

volatile bool pause = false;

volatile uint32_t pause_time = 0;

volatile bool let_music_stop = false;

uint8_t buttons_pin[10] = {8, 21, 0, 27, 26, 17, 9, 16, 1, 28};

float conversion_factor = 3.3f / (1 << 12);

float v_bat = 0.0;
string v_bat_string = "";

volatile bool keypad = false;

volatile bool display_on = true;

string information_string[12] = {
    "",
#ifdef ModelB
    "    Pico Pi DAP Zero Model B",
#else
    "        Pico Pi DAP Zero",
#endif
    "",
    "",
    version_picopidap_zero,
    "",
    "",
    "",    
    "",
    "",
    "",
    ""
};

uint32_t system_bat_time = 0;

FIL fil;
DIR dir;
FRESULT fr;
string pmp_file = "file.txt";
string pmp_file2 = "file2.txt";
string pmp_path = ".ppdap";
string pmp_vol = "volume.txt";
string pmp_playing_mode = "playing_mode.txt";

volatile bool file_exist = false;
volatile bool volume_write = false;
volatile bool album_art_write = false;
volatile bool playing_mode_write = false;

volatile uint16_t rotate_count = 0;
volatile bool font_larger_than_tft[14] = {false, false, false, false, false, false, false, false, false, false, false, false, false, false};
volatile bool font_larger_than_tft_pre = false;
volatile uint16_t font_pixel[14] = {0};

#define font_larger_than_tft_wait_interval 25
#define font_larger_than_tft_last_wait 1000
uint32_t font_larger_than_tft_wait_time = 0;
volatile uint8_t player_screen_rotate_num = 1;

pico_tag *pico_tag1;

volatile uint32_t audio_start_seek = 0;

volatile bool seeking = false;
volatile bool seek = false;
volatile bool audio_decoder = false;
volatile bool audio_decoder_pre = false;

#define status_bar_height 15

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite *spr_player[4];
TFT_eSprite spr_status_bar[2] = {TFT_eSprite(&tft), TFT_eSprite(&tft)}; // 0:left, 1:right
#define status_bar_right_length 93                                      //15 * 2 + 9 * (3 + 4)
#define status_bar_left_length (TFT_WIDTH - status_bar_right_length)
TFT_eSprite *spr_home[5];
TFT_eSprite *spr_information[12];
vector<TFT_eSprite> sprite_explorer;

bmp_shinonome16 *font_bmp;

array<string, 4> player_screen;

uint32_t reboot_count = 0x7fffffff;
bool system_first_time = false;
bool dac_display_first_time = false;

#ifdef ModelB
static const uint8_t brightness[5] = {100, 25, 18, 13, 8};
#else
static const uint8_t brightness[5] = {100, 45, 42, 38, 35};
#endif // ModelB

uint16_t w_jpeg = 0, h_jpeg = 0;

#define album_art_width 160
#define album_art_height 160

#define num_keys 10 // how much keys (buttons)

enum status_bar_type
{
    status_bar_left = 0,
    status_bar_right,
};

#define explorer_row_max 15

int brightness_select = 0;

#define seek_step 1000

string jpeg_file_name = "";

string music_file_data = "";

volatile bool sd_status = true;

volatile int jpeg_file_size_pre = 0;

volatile bool usb_dac_mode = false;

int digital_filter = -1;

int playing_mode = playing_mode_normal;
volatile bool repeat_next = false;

volatile bool wait_core1_setup = true;

#ifdef DAC_FPGA_DeltaSigma
uint32_t mclk_44_1k  = (22579200 * 4);
uint32_t mclk_48k = (24576000 * 4);
#else
uint32_t mclk_44_1k = (22579200 * 1);
uint32_t mclk_48k = (24576000 * 1);
#endif

#ifdef ModelB
bool softvol = false;
#endif

void status_bar_left_update(uint8_t play_mode);
void status_bar_right_update();

void get_v_bat();
uint8_t get_key();
void gpio_callback(uint gpio, uint32_t events);
void playing_time_update();
void playerScreen();
void home_up();
void home_down();
void explorer_up();
void explorer_down();
void explorer_in();
void exploer_out();
array<char, 12> get_char(int bin_num);
int get_width(int num);
uint32_t get_num(char &chara);
FRESULT scan_files_to_string(
    char *path /* Start node to be scanned (***also used as work area***) */
);
FRESULT scan_files(
    char *path /* Start node to be scanned (***also used as work area***) */
);
void init_key();
void core1();

void explorer_tft(vector<TFT_eSprite> *sprite_explorer_tft, uint16_t start, uint16_t num);
void information_tft();

void get_v_bat()
{
    v_bat = adc_read() * conversion_factor * 3.0;
    stringstream v_bat_stream;
    v_bat_stream << setprecision(2) << v_bat << "V"; // x.xV
    v_bat_string = v_bat_stream.str();
}

void get_v_bat_2()
{
    v_bat = adc_read() * conversion_factor * 3.0;
    stringstream v_bat_stream;
    v_bat_stream << setprecision(3) << " " << v_bat << "V"; // x.xx V
    v_bat_string = v_bat_stream.str();
}

// Callback from TJpg_Decoder: one decoded block (MCU) in native RGB565.
// The block is pushed to the display in one SPI burst. When the picture is
// larger than the art area it is shrunk with a nearest neighbour lookup per
// block (the old code issued one SPI transaction per pixel, with a double
// division for each of them).
static uint16_t jpeg_block_buf[32 * 32];
static volatile bool album_art_incomplete = false; // drawing was interrupted by a key

bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap)
{
    int x_offset = (tft.width() - album_art_width) / 2;
    bool swap = tft.getSwapBytes();
    tft.setSwapBytes(true);

    if (w_jpeg <= album_art_width && h_jpeg <= album_art_height)
    {
        tft.pushImage(x_offset + x, y + status_bar_height, w, h, bitmap);
    }
    else
    {
        // scale factor in 16.16 fixed point (>= 1.0 here)
        uint32_t f = (uint32_t)(jpeg_scale_factor * 65536.0);
        if (f < 65536)
        {
            f = 65536;
        }
        // destination pixels whose source falls inside this block
        int dx0 = (int)((((uint32_t)x << 16) + f - 1) / f);
        int dx1 = (int)((((uint32_t)(x + w) << 16) + f - 1) / f); // exclusive
        int dy0 = (int)((((uint32_t)y << 16) + f - 1) / f);
        int dy1 = (int)((((uint32_t)(y + h) << 16) + f - 1) / f);
        if (dx1 > album_art_width)
        {
            dx1 = album_art_width;
        }
        if (dy1 > album_art_height)
        {
            dy1 = album_art_height;
        }
        int dw = dx1 - dx0;
        int dh = dy1 - dy0;
        if (dw > 0 && dh > 0 && dw * dh <= (int)(sizeof(jpeg_block_buf) / sizeof(jpeg_block_buf[0])))
        {
            uint16_t *dst = jpeg_block_buf;
            for (int dy = dy0; dy < dy1; dy++)
            {
                int sy = (int)(((uint32_t)dy * f) >> 16) - y;
                if (sy >= h)
                {
                    sy = h - 1;
                }
                const uint16_t *row = bitmap + sy * w;
                for (int dx = dx0; dx < dx1; dx++)
                {
                    int sx = (int)(((uint32_t)dx * f) >> 16) - x;
                    if (sx >= w)
                    {
                        sx = w - 1;
                    }
                    *dst++ = row[sx];
                }
            }
            tft.pushImage(x_offset + dx0, dy0 + status_bar_height, dw, dh, jpeg_block_buf);
        }
    }

    tft.setSwapBytes(swap);

    // stop drawing as soon as a navigation key is pressed: prev / select /
    // next / back / player (keys 4 5 6 7 9), so the UI reacts immediately
    static const uint8_t nav_keys[5] = {4, 5, 6, 7, 9};
    for (int k = 0; k < 5; k++)
    {
        if (!gpio_get(buttons_pin[nav_keys[k] - 1]))
        {
            album_art_incomplete = true;
            return 0;
        }
    }

    if (play_time_update)
    {
        playing_time_update();
        play_time_update = false;
    }

    // Return 1 to decode next block
    return 1;
}

void album_art(string file_name, bool embedded, int art_offset = 0, int art_size = 0)
{
    tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);

    int jpeg_scale = 1;
    x_jpeg = 0;
    y_jpeg = 0;

    x_tft = 0;
    y_tft = 0;

    tft_written_check[0] = 0;
    tft_written_check[1] = 0;

    jpeg_scale_factor = 0.0;

    uint16_t w = 0, h = 0;
    if (embedded)
    {
        TJpgDec->getSdAudioJpgSize(&w, &h, file_name.c_str(), art_offset, art_size);
    }
    else
    {
        TJpgDec->getSdJpgSize(&w, &h, file_name.c_str());
    }

    if (w > 0)
    {
        if (w < album_art_width * 2)
        {
            jpeg_scale = 1;
            TJpgDec->setJpgScale(jpeg_scale);
        }
        else if (w < album_art_width * 4)
        {
            jpeg_scale = 2;
            TJpgDec->setJpgScale(jpeg_scale);
        }
        else if (w < album_art_width * 8)
        {
            jpeg_scale = 4;
            TJpgDec->setJpgScale(jpeg_scale);
        }
        else
        {
            jpeg_scale = 8;
            TJpgDec->setJpgScale(jpeg_scale);
        }

        if (w >= h)
        {
            jpeg_scale_factor = (double)w / ((double)album_art_width * (double)(jpeg_scale));
        }
        else
        {
            jpeg_scale_factor = (double)h / ((double)album_art_width * (double)(jpeg_scale));
        }

        tft_start = true;

        if (embedded)
        {
            TJpgDec->drawSdAudioJpg(0, 0, file_name.c_str(), art_offset, art_size);
        }
        else
        {
            TJpgDec->drawSdJpg(0, 0, file_name.c_str());
        }
    }
}

uint32_t get_cover_offset(string file_name, uint32_t offset) // get jpeg offset for embedded album art
{
    // look for the JPEG SOI + marker in the first bytes of the picture block
    FIL jpeg_fil;
    if (f_open(&jpeg_fil, file_name.c_str(), FA_READ) != FR_OK)
    {
        return 0;
    }
    f_lseek(&jpeg_fil, offset);
    static uint8_t buf[1200 + 4];
    UINT br = 0;
    f_read(&jpeg_fil, buf, sizeof(buf), &br);
    f_close(&jpeg_fil);
    for (UINT i = 0; i + 3 < br; i++)
    {
        if (buf[i] == 0xFF && buf[i + 1] == 0xD8 && buf[i + 2] == 0xFF &&
            (buf[i + 3] == 0xE0 || buf[i + 3] == 0xE1 || buf[i + 3] == 0xDB))
        {
            return offset + i;
        }
    }
    return 0;
}

// OR 8 pixels (MSB = leftmost) into a 1 bpp sprite row at column `col`
static inline void put_bits8(uint8_t *buf, int stride, int width, int y, int col, uint8_t bits)
{
    if (bits == 0 || col >= width || col < 0)
    {
        return;
    }
    int keep = width - col;
    if (keep < 8)
    {
        bits &= (uint8_t)(0xFF << (8 - keep));
    }
    uint8_t *row = buf + y * stride;
    int byte = col >> 3;
    int sh = col & 7;
    row[byte] |= (uint8_t)(bits >> sh);
    if (sh && (byte + 1) < stride)
    {
        row[byte + 1] |= (uint8_t)(bits << (8 - sh));
    }
}

// Draws a 16 px high shinonome glyph. Same pixel placement as the original
// drawPixel() version (glyph columns x+1 .. x+8 / x+16), but written straight
// into the 1 bpp sprite buffer.
void draw_font(TFT_eSprite *spr_font, unsigned char *bmp, bool half_width, int x)
{
    uint8_t *buf = (spr_font->getColorDepth() == 1) ? (uint8_t *)spr_font->getPointer() : nullptr;
    if (!buf)
    {
        for (int y_pixel = 0; y_pixel < 16; y_pixel++)
        {
            for (int x_pixel = 0; x_pixel < 8; x_pixel++)
            {
                if ((bmp[2 * y_pixel] & (1 << x_pixel)) > 0)
                {
                    spr_font->drawPixel((8 - x_pixel) + x, y_pixel, TFT_WHITE);
                }
                if (!half_width && ((bmp[2 * y_pixel + 1] & (1 << x_pixel)) > 0))
                {
                    spr_font->drawPixel((16 - x_pixel) + x, y_pixel, TFT_WHITE);
                }
            }
        }
        return;
    }

    int width = spr_font->width();
    int stride = (width + 7) >> 3;
    int rows = spr_font->height();
    if (rows > 16)
    {
        rows = 16;
    }
    for (int y_pixel = 0; y_pixel < rows; y_pixel++)
    {
        put_bits8(buf, stride, width, y_pixel, x + 1, bmp[2 * y_pixel]);
        if (!half_width)
        {
            put_bits8(buf, stride, width, y_pixel, x + 9, bmp[2 * y_pixel + 1]);
        }
    }
}

uint8_t get_key()
{
    sleep_ms(10);
    uint8_t key = 0;
    for (key = 0; key < num_keys; key++)
    {
        if (!gpio_get(buttons_pin[key]))
        {
            break;
        }
    }
    key++;

    return key;
}

void gpio_callback(uint gpio, uint32_t events)
{
    key_interrupt = true;
}

void player_tft(int num, TFT_eSprite *sprite_player_tft)
{
    sprite_player_tft->fillScreen(TFT_BLACK);
    font_larger_than_tft[num] = false;
    uint16_t sprite_width = 0;
    vector<array<char, 32>> bmp_array_vector;
    vector<bool> width_is_16;

    vector<string> string_vector;
    int pos;
    unsigned char lead;
    int char_size;

    for (pos = 0; pos < player_screen[num].size(); pos += char_size) // get character size (byte)
    {

        lead = player_screen[num][pos];

        if (lead < 0x80)
        {
            char_size = 1;
        }
        else if (lead < 0xE0)
        {
            char_size = 2;
        }
        else if (lead < 0xF0)
        {
            char_size = 3;
        }
        else
        {
            char_size = 4;
        }
        string_vector.push_back(player_screen[num].substr(pos, char_size));
    }

    for (int j = 0; j < string_vector.size(); j++)
    {
        string font_character = string_vector[j];
        font_bmp->bmp_shinonome16_get(font_character);
        bmp_array_vector.push_back(font_bmp->character);
        width_is_16.push_back(font_bmp->width_is_16);
        if (font_bmp->width_is_16)
        {
            sprite_width += 16;
        }
        else
        {
            sprite_width += 8;
        }
    }
    if (sprite_width < tft.width())
    {
        sprite_width = tft.width();
    }

    sprite_player_tft->deleteSprite();
    sprite_player_tft->setColorDepth(1);
    sprite_player_tft->createSprite(sprite_width, 16);
    unsigned char bmp[32];

    uint16_t x_sprite = 0;
    for (int j = 0; j < string_vector.size(); j++)
    {
        for (int k = 0; k < 32; k++) // 8x32=16x16
        {
            bmp[k] = bmp_array_vector[j][k];
        }
        if (width_is_16[j])
        {
            draw_font(sprite_player_tft, bmp, false, x_sprite);
            x_sprite += 16;
        }
        else
        {
            draw_font(sprite_player_tft, bmp, true, x_sprite);
            x_sprite += 8;
        }
    }
    if (x_sprite > tft.width())
    {
        font_larger_than_tft[num] = true;
    }
    font_pixel[num] = x_sprite;
}

void get_music_file_data()
{
    recursive_mutex_enter_blocking(&track_mutex);
    music_file_data = to_string(pico_tag1->bits_per_sample) + "/" + to_string(pico_tag1->sampling_rate) + " ";
    recursive_mutex_exit(&track_mutex);
    switch (audio_type_pre)
    {
    case file_start:
        music_file_data += "    ";
        break;

    case wav_file:
        music_file_data += " WAV";
        break;

    case flac_file:
        music_file_data += "FLAC";
        break;

    case mp3_file:
        music_file_data += " MP3";
        break;

    case aac_file:
        music_file_data += " AAC";
        break;

    case opus_file:
        music_file_data += "OPUS";
        break;

    default:
        break;
    }
}

void playing_time_update()
{
    int playing_time_now;
    if (pause || !music_playing)
    {
        playing_time_now = (int)(((long)pause_time - (long)play_start) / 1000);
    }
    else
    {
        playing_time_now = (int)(((int)to_ms_since_boot(get_absolute_time()) - play_start) / 1000);
    }

    if (playing_time_now < 0)
    {
        playing_time_now = 0;
    }

    stringstream p_time;
    p_time << (int)(playing_time_now / 60) << ":" << setfill('0') << right << setw(2) << playing_time_now % 60 << " / " << (int)(duration / 60) << ":" << setfill('0') << right << setw(2) << duration % 60;
    string playing_time = p_time.str();

    while ((playing_time.length() + music_file_data.length()) < tft.width() / 8)
    {
        playing_time += " ";
    }

    if (playing_time_now <= 1)
    {
        get_music_file_data();
    }

    player_screen[0] = playing_time + music_file_data;

    player_tft(0, *spr_player);

    if (display_on)
    {
        spr_player[0]->pushSprite(0, album_art_height + status_bar_height);
        status_bar_right_update();
    }
}

void playerScreen()
{
    get_v_bat();

    recursive_mutex_enter_blocking(&track_mutex);
    string title = pico_tag1->title;
    string album = pico_tag1->album;
    string artist = pico_tag1->artist;

    if (title == "")
    {
        title = musics[music_select];
    }
    recursive_mutex_exit(&track_mutex);

    player_screen.fill("");
    player_screen[0] = "";
    player_screen[1] = title;
    player_screen[2] = album;
    player_screen[3] = artist;

    get_music_file_data();

    for (int i = 0; i < 4; i++)
    {
        player_tft(i, spr_player[i]);
        spr_player[i]->pushSprite(0, album_art_height + status_bar_height + 16 * i);
    }

    playing_time_update();
}

bool is_audio_file(string file_to_check)
{
    string flac = ".flac";
    string opus = ".opus";
    string wav = ".wav";
    string mp3 = ".mp3";
    string aac = ".aac";
    if ((file_to_check.size() >= flac.size() &&
         file_to_check.find(flac, file_to_check.size() - flac.size()) != std::string::npos) ||
        (file_to_check.size() >= opus.size() &&
         file_to_check.find(opus, file_to_check.size() - opus.size()) != std::string::npos) ||
        (file_to_check.size() >= wav.size() &&
         file_to_check.find(wav, file_to_check.size() - wav.size()) != std::string::npos) ||
        (file_to_check.size() >= mp3.size() &&
         file_to_check.find(mp3, file_to_check.size() - mp3.size()) != std::string::npos) ||
        (file_to_check.size() >= aac.size() &&
         file_to_check.find(aac, file_to_check.size() - aac.size()) != std::string::npos))
    {
        return true;
    }
    else
    {
        return false;
    }
}

void status_bar_left_update(uint8_t play_mode)
{
    spr_status_bar[status_bar_left].fillScreen(TFT_BLACK);
    spr_status_bar[status_bar_left].setCursor(0, 0);
    spr_status_bar[status_bar_left].loadFont(icon_font);
    if (play_mode == 1)
    {
        spr_status_bar[status_bar_left].print("g"); //play
    }
    else if (play_mode == 0)
    {
        spr_status_bar[status_bar_left].print("h"); //pause
    }
    spr_status_bar[status_bar_left].unloadFont();
    if (!sd_status)
    {
        spr_status_bar[status_bar_left].loadFont(num_font);
        spr_status_bar[status_bar_left].print("  SD Error");
        spr_status_bar[status_bar_left].unloadFont();
    }

    switch (playing_mode)
    {
    case playing_mode_normal:
        break;

    case playing_mode_repeat_1:
        spr_status_bar[status_bar_left].loadFont(num_font);
        spr_status_bar[status_bar_left].print(" Rp1");
        spr_status_bar[status_bar_left].unloadFont();
        break;

    case playing_mode_repeat_directory:
        spr_status_bar[status_bar_left].loadFont(num_font);
        spr_status_bar[status_bar_left].print(" RpD");
        spr_status_bar[status_bar_left].unloadFont();
        break;

    case playing_mode_repeat_all:
        spr_status_bar[status_bar_left].loadFont(num_font);
        spr_status_bar[status_bar_left].print(" RpA");
        spr_status_bar[status_bar_left].unloadFont();
        break;

    default:
        break;
    }

    spr_status_bar[status_bar_left].pushSprite(0, 0);
}

void status_bar_right_update()
{
    stringstream p_volume;
    p_volume << setfill('0') << right << setw(3) << (int)volume;
    string volume_str = p_volume.str();
    spr_status_bar[1].fillScreen(TFT_BLACK);

    spr_status_bar[status_bar_right].setCursor(0, 0);

    spr_status_bar[status_bar_right].loadFont(icon_font);
    spr_status_bar[status_bar_right].print("d"); //volume
    spr_status_bar[status_bar_right].unloadFont();

    spr_status_bar[status_bar_right].loadFont(num_font);
    spr_status_bar[status_bar_right].print(volume_str.c_str());
    spr_status_bar[status_bar_right].unloadFont();

    spr_status_bar[status_bar_right].loadFont(icon_font);
    spr_status_bar[status_bar_right].print("c"); //battery
    spr_status_bar[status_bar_right].unloadFont();

    spr_status_bar[status_bar_right].loadFont(num_font);
    spr_status_bar[status_bar_right].print(v_bat_string.c_str());
    spr_status_bar[status_bar_right].unloadFont();

    spr_status_bar[status_bar_right].pushSprite(tft.width() - status_bar_right_length, 0);
}

void invert_sprite(TFT_eSprite *sprite)
{
    if (sprite->getColorDepth() == 1)
    {
        // 1 bpp: one bit per pixel, rows padded to a multiple of 8 pixels
        uint8_t *p = (uint8_t *)sprite->getPointer();
        if (p)
        {
            uint32_t bytes = (uint32_t)((sprite->width() + 7) >> 3) * sprite->height();
            for (uint32_t i = 0; i < bytes; i++)
            {
                p[i] = ~p[i];
            }
            return;
        }
    }
    for (int a = 0; a < sprite->width(); a++)
    {
        for (int b = 0; b < sprite->height(); b++)
        {
            if (sprite->readPixel(a, b) == TFT_BLACK)
            {
                sprite->drawPixel(a, b, TFT_WHITE);
            }
            else
            {
                sprite->drawPixel(a, b, TFT_BLACK);
            }
        }
    }
}

void home_tft()
{
    for (int i = 0; i < sizeof(home_string) / sizeof(home_string[0]); i++)
    {
        spr_home[i] = new TFT_eSprite(&tft);
        spr_home[i]->setColorDepth(1);
        spr_home[i]->createSprite(tft.width(), 16);

        for (int j = 0; j < home_string[i].length(); j++)
        {
            string home_string_character = home_string[i];
            string string_character = home_string_character.substr(j, 1);
            font_bmp->bmp_shinonome16_get(string_character);
            unsigned char bmp[32];
            array<char, 32> bmp_array;
            bmp_array = font_bmp->character;

            for (int k = 0; k < 32; k++)
            {
                bmp[k] = bmp_array[k];
            }
            draw_font(spr_home[i], bmp, true, j * 8);
        }
        if (i == player_select)
        {
            invert_sprite(spr_home[i]);
        }
        spr_home[i]->pushSprite(0, status_bar_height + 16 * i);
    }
}

void home_up()
{
    if (player_select != 0)
    {
        invert_sprite(spr_home[player_select]);
        spr_home[player_select]->pushSprite(0, status_bar_height + 16 * player_select);
        player_select--;
        invert_sprite(spr_home[player_select]);
        spr_home[player_select]->pushSprite(0, status_bar_height + 16 * player_select);
    }
}

void home_down()
{
    if (player_select + 1 < sizeof(home_string) / sizeof(home_string[0]))
    {
        invert_sprite(spr_home[player_select]);
        spr_home[player_select]->pushSprite(0, status_bar_height + 16 * player_select);
        player_select++;
        invert_sprite(spr_home[player_select]);
        spr_home[player_select]->pushSprite(0, status_bar_height + 16 * player_select);
    }
}

// ---------------------------------------------------------------------------
// DAC menu: 2 / 8 select the item, 4 / 6 change it (long press repeats and
// speeds up), any other key saves and returns to the home screen.
// Changes are applied to the DAC immediately.
// ---------------------------------------------------------------------------
static int dac_menu_sel = 0;

static int dac_menu_item_num()
{
    return ((dac1->get_digital_filter_num() > 0) ? 1 : 0) + dac1->get_param_num();
}

// item index -> parameter index (-1 = digital filter)
static int dac_menu_param(int item)
{
    return (dac1->get_digital_filter_num() > 0) ? (item - 1) : item;
}

static string pad_right(string text, size_t width)
{
    while (text.size() < width)
    {
        text += " ";
    }
    return text;
}

static void dac_menu_draw()
{
    for (int i = 0; i < 12; i++)
    {
        information_string[i] = "";
    }
    information_string[1] = dac_data_string[2];
    information_string[2] = dac_data_string[3];

    int line = 4;
    int n = dac_menu_item_num();
    for (int item = 0; item < n && line < 11; item++)
    {
        string mark = (item == dac_menu_sel) ? ">" : " ";
        int p = dac_menu_param(item);
        if (p < 0)
        {
            information_string[line++] = mark + " Digital filter";
            information_string[line++] = "  " + dac1->get_digital_filter_strs(digital_filter);
        }
        else
        {
            information_string[line++] = mark + " " + pad_right(dac1->get_param_name(p), 16) +
                                         dac1->get_param_value_str(p, dac_param_values[p]);
        }
    }
    if (n == 0)
    {
        information_string[6] = "      No adjustable item";
    }
    information_string[11] = "  2/8:item 4/6:change";
    information_tft();
}

static void dac_menu_change(int dir, int step)
{
    int p = dac_menu_param(dac_menu_sel);
    if (p < 0)
    {
        int num = dac1->get_digital_filter_num();
        digital_filter = (digital_filter + dir + num) % num;
        dac1->set_digital_filter(digital_filter);
    }
    else if (p < DAC_PARAM_MAX)
    {
        int v = dac_param_values[p] + dir * step;
        if (v < dac1->get_param_min(p))
        {
            v = dac1->get_param_min(p);
        }
        if (v > dac1->get_param_max(p))
        {
            v = dac1->get_param_max(p);
        }
        dac_param_values[p] = v;
        dac1->set_param(p, v);
    }
    dac_menu_draw();
}

// read the tag of the selected track directly on core1
static void load_tag_core1()
{
    recursive_mutex_enter_blocking(&track_mutex);
    load_current_tag();
    recursive_mutex_exit(&track_mutex);
}

void home_select()
{
    player_mode = player_select;
    home_screen_mode = false;
    for (int i = 0; i < sizeof(home_string) / sizeof(home_string[0]); i++)
    {
        delete spr_home[i];
    }
    player_select = 0;
    if (player_mode == player_explorer) // explorer
    {
        get_directory_list = new getDirectoryList;

        get_directory_list->path = "/";

        get_directory_list->get_dir_name_list(); // read on core1 (FatFs is reentrant)

        tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);

        if (get_directory_list->name_list.size() < explorer_row_max)
        {
            if (get_directory_list->name_list.size() == 0) // empty
            {
                explorer_tft(&sprite_explorer, 0, 1);
            }
            else
            {
                explorer_tft(&sprite_explorer, 0, get_directory_list->name_list.size());
            }
        }
        else
        {
            explorer_tft(&sprite_explorer, 0, explorer_row_max - 1);
        }
        invert_sprite(&sprite_explorer[0]);
        for (int i = 0; i < sprite_explorer.size(); i++)
        {
            sprite_explorer[i].pushSprite(0, status_bar_height + 16 * i);
        }
    }
    else if (player_mode == player_system) // system
    {
        system_first_time = true;
        reboot_count = 0x7fffffff;
        get_v_bat_2();

        for (int i = 0; i < sizeof(dac_data_string) / sizeof(dac_data_string[0]); i++)
        {
            information_string[i] = dac_data_string[i];
        }

        information_string[6] = "         Bat = " + v_bat_string;
        information_tft();
        system_bat_time = to_ms_since_boot(get_absolute_time());
    }
    else if (player_mode == usb_dac)
    {
        if (dac1->get_digital_filter_num() > 0)
        {
            read_digital_filter(); // core1 reads the card itself
            if (digital_filter >= 0)
            {
                dac1->set_digital_filter(digital_filter);
            }
        }

        usb_dac_mode = true;
        information_string[2] = dac_data_string[2];
        information_string[3] = "             USB-DAC";

        system_bat_time = to_ms_since_boot(get_absolute_time());
        get_v_bat();
        volume = 100;
        playing_mode = playing_mode_normal;
        status_bar_right_update();
        status_bar_left_update(false);
        tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
        information_tft();
    }
    else if (player_mode == dac) // dac setting
    {
        read_digital_filter(); // core1 reads the card itself
        if ((dac1->get_digital_filter_num() > 0) && (digital_filter < 0))
        {
            digital_filter = 0;
        }
        dac_menu_sel = 0;
        dac_display_first_time = true;
        dac_menu_draw();
    }
}

void information_tft()
{
    for (volatile int i = 0; i < (sizeof(information_string) / sizeof(information_string[0])); i++)
    {
        if (!spr_information[i])
        {
            spr_information[i] = new TFT_eSprite(&tft);
            spr_information[i]->setColorDepth(1);
            spr_information[i]->createSprite(tft.width(), 16);
        }

        spr_information[i]->fillScreen(TFT_BLACK);

        for (int j = 0; j < information_string[i].length(); j++)
        {
            string information_string_character = information_string[i];
            string string_character = information_string_character.substr(j, 1);
            font_bmp->bmp_shinonome16_get(string_character);
            unsigned char bmp[32];
            array<char, 32> bmp_array;
            bmp_array = font_bmp->character;

            for (int k = 0; k < 32; k++)
            {
                bmp[k] = bmp_array[k];
            }
            draw_font(spr_information[i], bmp, true, j * 8);
        }
        spr_information[i]->pushSprite(0, status_bar_height + 16 * i);
    }
}

void explorer_tft(vector<TFT_eSprite> *sprite_explorer_tft, uint16_t start, uint16_t num)
{
    sprite_explorer_tft->resize(0, TFT_eSprite(&tft));
    sprite_explorer_tft->resize(num, TFT_eSprite(&tft));
    for (int i = start; i < start + num; i++)
    {
        uint16_t sprite_width = 0;
        vector<array<char, 32>> bmp_array_vector;
        vector<bool> width_is_16;

        vector<string> string_vector;
        int pos;
        unsigned char lead;
        int char_size;

        for (pos = 0; pos < get_directory_list->name_list[i].size(); pos += char_size)
        {

            lead = get_directory_list->name_list[i][pos];

            if (lead < 0x80)
            {
                char_size = 1;
            }
            else if (lead < 0xE0)
            {
                char_size = 2;
            }
            else if (lead < 0xF0)
            {
                char_size = 3;
            }
            else
            {
                char_size = 4;
            }
            string_vector.push_back(get_directory_list->name_list[i].substr(pos, char_size));
        }

        for (int j = 0; j < string_vector.size(); j++)
        {
            string string_character = string_vector[j];
            font_bmp->bmp_shinonome16_get(string_character);
            bmp_array_vector.push_back(font_bmp->character);
            width_is_16.push_back(font_bmp->width_is_16);
            if (font_bmp->width_is_16)
            {
                sprite_width += 16;
            }
            else
            {
                sprite_width += 8;
            }
        }
        if (sprite_width < tft.width())
        {
            sprite_width = tft.width();
        }

        (*sprite_explorer_tft)[i - start].setColorDepth(1);
        (*sprite_explorer_tft)[i - start].createSprite(sprite_width, 16);
        unsigned char bmp[32];

        uint16_t x_sprite = 0;
        for (int j = 0; j < string_vector.size(); j++)
        {
            for (int k = 0; k < 32; k++)
            {
                bmp[k] = bmp_array_vector[j][k];
            }
            if (width_is_16[j])
            {
                draw_font(&(*sprite_explorer_tft)[i - start], bmp, false, x_sprite);
                x_sprite += 16;
            }
            else
            {
                draw_font(&(*sprite_explorer_tft)[i - start], bmp, true, x_sprite);
                x_sprite += 8;
            }
        }

        if (num == 1)
        {
            font_larger_than_tft[explorer_select] = false;
        }
        else
        {
            font_larger_than_tft[i - start] = false;
        }

        if (x_sprite > tft.width())
        {
            if (num == 1)
            {
                font_larger_than_tft[explorer_select] = true;
            }
            else
            {
                font_larger_than_tft[i - start] = true;
            }
        }
        if (num == 1)
        {
            font_pixel[explorer_select] = x_sprite;
        }
        else
        {
            font_pixel[i - start] = x_sprite;
        }
    }
}

void explorer_up()
{
    rotate_count = 0xffff - 1;
    if (player_select != 0)
    {
        if (player_select == explorer_select)
        {
            invert_sprite(&sprite_explorer[player_select]);
            sprite_explorer[player_select].pushSprite(0, status_bar_height + 16 * player_select);
            player_select--;
            invert_sprite(&sprite_explorer[player_select]);
            sprite_explorer[player_select].pushSprite(0, status_bar_height + 16 * player_select);
            explorer_select--;
        }
        else
        {
            if (explorer_select != 0)
            {
                invert_sprite(&sprite_explorer[explorer_select]);
                sprite_explorer[explorer_select].pushSprite(0, status_bar_height + 16 * explorer_select);
                player_select--;
                explorer_select--;
                invert_sprite(&sprite_explorer[explorer_select]);
                sprite_explorer[explorer_select].pushSprite(0, status_bar_height + 16 * explorer_select);
            }
            else
            {
                invert_sprite(&sprite_explorer[0]);
                for (int i = sprite_explorer.size() - 1; i > 0; i--)
                {
                    sprite_explorer[i].deleteSprite();
                    sprite_explorer[i].createSprite(sprite_explorer[i - 1].width(), sprite_explorer[i - 1].height());
                    sprite_explorer[i].fillScreen(TFT_BLACK);
                    sprite_explorer[i - 1].pushToSprite(&sprite_explorer[i], 0, 0);
                    font_larger_than_tft[i] = font_larger_than_tft[i - 1];
                    font_pixel[i] = font_pixel[i - 1];
                }
                player_select--;
                explorer_select = 0;
                vector<TFT_eSprite> sprite_tmp(1, TFT_eSprite(&tft));
                explorer_tft(&sprite_tmp, player_select, 1);
                sprite_explorer[0].deleteSprite();
                sprite_explorer[0].createSprite(sprite_tmp[0].width(), sprite_tmp[0].height());
                sprite_explorer[0].fillScreen(TFT_BLACK);
                sprite_tmp[0].pushToSprite(&sprite_explorer[0], 0, 0);
                invert_sprite(&sprite_explorer[0]);

                for (int i = 0; i < sprite_explorer.size(); i++)
                {
                    sprite_explorer[i].pushSprite(0, status_bar_height + 16 * i);
                }
            }
        }
    }
}

void explorer_down()
{
    rotate_count = 0xffff - 1;
    if (player_select + 1 < get_directory_list->name_list.size())
    {
        uint16_t explorer_select_pre = explorer_select;
        if ((explorer_select + 1) < sprite_explorer.size())
        {
            explorer_select++;
        }

        if ((player_select + 1) == explorer_select)
        {
            invert_sprite(&sprite_explorer[player_select]);
            sprite_explorer[player_select].pushSprite(0, status_bar_height + 16 * player_select);
            player_select++;
            invert_sprite(&sprite_explorer[player_select]);
            sprite_explorer[player_select].pushSprite(0, status_bar_height + 16 * player_select);
        }
        else
        {
            if (((explorer_select + 1) == sprite_explorer.size()) && ((explorer_select_pre + 1) == sprite_explorer.size()))
            {
                invert_sprite(&sprite_explorer[sprite_explorer.size() - 1]);
                for (int i = 0; i < sprite_explorer.size() - 1; i++)
                {
                    sprite_explorer[i].deleteSprite();
                    sprite_explorer[i].createSprite(sprite_explorer[i + 1].width(), sprite_explorer[i + 1].height());
                    sprite_explorer[i].fillScreen(TFT_BLACK);
                    sprite_explorer[i + 1].pushToSprite(&sprite_explorer[i], 0, 0);
                    font_larger_than_tft[i] = font_larger_than_tft[i + 1];
                    font_pixel[i] = font_pixel[i + 1];
                }
                player_select++;
                explorer_select = sprite_explorer.size() - 1;
                vector<TFT_eSprite> sprite_tmp(1, TFT_eSprite(&tft));
                explorer_tft(&sprite_tmp, player_select, 1);
                sprite_explorer[sprite_explorer.size() - 1].deleteSprite();
                sprite_explorer[sprite_explorer.size() - 1].createSprite(sprite_tmp[0].width(), sprite_tmp[0].height());
                sprite_explorer[sprite_explorer.size() - 1].fillScreen(TFT_BLACK);
                sprite_tmp[0].pushToSprite(&sprite_explorer[sprite_explorer.size() - 1], 0, 0);
                invert_sprite(&sprite_explorer[sprite_explorer.size() - 1]);

                for (int i = 0; i < sprite_explorer.size(); i++)
                {
                    sprite_explorer[i].pushSprite(0, status_bar_height + 16 * i);
                }
            }
            else
            {
                invert_sprite(&sprite_explorer[explorer_select - 1]);
                sprite_explorer[explorer_select - 1].pushSprite(0, status_bar_height + 16 * (explorer_select - 1));

                player_select++;

                invert_sprite(&sprite_explorer[explorer_select]);
                sprite_explorer[explorer_select].pushSprite(0, status_bar_height + 16 * explorer_select);
            }
        }
    }
}

void explorer_in()
{
    rotate_count = 0xffff - 1;
    if (get_directory_list->is_dir[player_select]) // selected is directory
    {
        get_directory_list->path = get_directory_list->path + "/" + get_directory_list->name_list[player_select];
        get_directory_list->update(); // read on core1 (FatFs is reentrant)
        player_select = 0;
        explorer_select = 0;

        tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);

        if (get_directory_list->name_list.size() < explorer_row_max)
        {
            if (get_directory_list->name_list.size() == 0)
            {
                explorer_tft(&sprite_explorer, 0, 1);
            }
            else
            {
                explorer_tft(&sprite_explorer, 0, get_directory_list->name_list.size());
            }
        }
        else
        {
            explorer_tft(&sprite_explorer, 0, explorer_row_max - 1);
        }
        invert_sprite(&sprite_explorer[0]);
        for (int i = 0; i < sprite_explorer.size(); i++)
        {
            sprite_explorer[i].pushSprite(0, status_bar_height + 16 * i);
        }
    }
    else // selected is file
    {
        dir_selected = player_select;

        if (music_playing || pause)
        {
            music_playing = 0;
            music_playing_pre = 1;

            let_music_stop = true;

            while (let_music_stop)
            {
            }
            pause = false;
        }

        status_bar_left_update(1);

        recursive_mutex_enter_blocking(&track_mutex);
        music_path = get_directory_list->path;
        musics = get_directory_list->name_list;
        music_select = player_select;
        recursive_mutex_exit(&track_mutex);
        string file_name = get_directory_list->name_list[dir_selected];
        if (get_directory_list->jpeg_file != "")
        {
            jpeg_file_name = music_path + "/" + get_directory_list->jpeg_file;
        }
        else
        {
            jpeg_file_name = "";
        }
        if (is_audio_file(file_name)) // if selected is music file
        {
            tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
            load_tag_core1();
            jpeg_file_size_pre = 0;
            draw_album_art(); // runs on core1 now (was handed to core0)
            music_playing = 1;
            music_playing_pre = 0;
            player_screen_mode = true;
            play_start = to_ms_since_boot(get_absolute_time());
            play_update = to_ms_since_boot(get_absolute_time());

            status_bar_left_update(1);
            playerScreen();
        }
    }
}

void exploer_out()
{
    rotate_count = 0xffff - 1;
    if (get_directory_list->path != "/")
    {
        string path_string = "";
        vector<string> path_splitted = split(get_directory_list->path, "/");
        if (path_splitted.size() == 2)
        {
            path_string = "/";
        }
        else
        {
            for (int i = 1; i < (path_splitted.size() - 1); i++)
            {
                path_string += "/" + path_splitted[i];
            }
        }
        get_directory_list->path = path_string;
        get_directory_list->update(); // read on core1 (FatFs is reentrant)
        player_select = 0;
        explorer_select = 0;

        for (int i = 0; i < get_directory_list->name_list.size(); i++)
        {
            if (get_directory_list->name_list[i] == path_splitted[path_splitted.size() - 1])
            {
                player_select = i;
                int tmp;
                if (get_directory_list->name_list.size() > (explorer_row_max - 1))
                {
                    //-------------------------------
                    if (i >= 14)
                    {
                        tmp = -13;
                    }
                    else
                    {
                        tmp = -i;
                    }
                }
                else
                {
                    tmp = -i;
                }
                //-------------------------------
                if (tmp < 0)
                {
                    explorer_select = -tmp;
                }
                else
                {
                    explorer_select = 0;
                }
                break;
            }
        }
        if (get_directory_list->name_list.size() < (explorer_row_max - 1))
        {
            player_select = explorer_select;
        }

        tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);

        if (get_directory_list->name_list.size() < explorer_row_max)
        {
            explorer_tft(&sprite_explorer, 0, get_directory_list->name_list.size());
        }
        else
        {
            explorer_tft(&sprite_explorer, player_select - explorer_select, explorer_row_max - 1);
        }
        invert_sprite(&sprite_explorer[explorer_select]);

        for (int i = 0; i < sprite_explorer.size(); i++)
        {
            sprite_explorer[i].pushSprite(0, status_bar_height + 16 * i);
        }
    }
}

void player_screen_to_explorer()
{
    player_screen_mode = false;
    rotate_count = 0xffff - 1;
    player_screen_rotate_num = 1;

    tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
    explorer_tft(&sprite_explorer, 0, 0);
    if (get_directory_list->name_list.size() < explorer_row_max)
    {
        explorer_tft(&sprite_explorer, 0, get_directory_list->name_list.size());
    }
    else
    {
        explorer_tft(&sprite_explorer, player_select - explorer_select, (explorer_row_max - 1));
    }
    invert_sprite(&sprite_explorer[explorer_select]);
    for (int i = 0; i < sprite_explorer.size(); i++)
    {
        sprite_explorer[i].pushSprite(0, status_bar_height + 16 * i);
    }
}

FRESULT scan_files_to_string(
    char *path /* Start node to be scanned (***also used as work area***) */
)
{
    FRESULT res;
    DIR dir;
    UINT i;
    static FILINFO fno;

    res = f_opendir(&dir, path); /* Open the directory */
    if (res == FR_OK)
    {
        for (;;)
        {
            res = f_readdir(&dir, &fno); /* Read a directory item */
            if (res != FR_OK || fno.fname[0] == 0)
                break; /* Break on error or end of dir */
            if (fno.fattrib & AM_DIR)
            { /* It is a directory */
                i = strlen(path);
                dirs.push_back(string(&path[i]) + string(fno.fname));
                res = scan_files_to_string(path); /* Enter the directory */
                if (res != FR_OK)
                    break;
                path[i] = 0;
            }
            else
            { /* It is a file. */
                dirs.push_back(string(path) + string(fno.fname));
            }
        }
        f_closedir(&dir);
    }

    return res;
}

FRESULT scan_files(
    char *path /* Start node to be scanned (***also used as work area***) */
)
{
    FRESULT res;
    DIR dir;
    UINT i;
    static FILINFO fno;

    res = f_opendir(&dir, path); /* Open the directory */
    if (res == FR_OK)
    {
        for (;;)
        {
            res = f_readdir(&dir, &fno); /* Read a directory item */
            if (res != FR_OK || fno.fname[0] == 0)
                break; /* Break on error or end of dir */
            if (fno.fattrib & AM_DIR)
            { /* It is a directory */
                i = strlen(path);
                sprintf(&path[i], "/%s", fno.fname);
                res = scan_files(path); /* Enter the directory */
                if (res != FR_OK)
                    break;
                path[i] = 0;
            }
        }
        f_closedir(&dir);
    }

    return res;
}

void init_key()
{
    for (int i = 0; i < num_keys; i++)
    {
        gpio_init(buttons_pin[i]);
        gpio_set_dir(buttons_pin[i], GPIO_IN);
        gpio_pull_up(buttons_pin[i]);
        gpio_set_irq_enabled_with_callback(buttons_pin[i], GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true, &gpio_callback);
    }
}

void rotate_file_name_explorer()
{
    if (font_larger_than_tft[explorer_select])
    {
        if (font_pixel[explorer_select] > (rotate_count + tft.width()))
        {
            if (to_ms_since_boot(get_absolute_time()) - font_larger_than_tft_wait_time > font_larger_than_tft_wait_interval)
            {
                font_larger_than_tft_wait_time = to_ms_since_boot(get_absolute_time());
                rotate_count++;
                font_larger_than_tft_pre = font_larger_than_tft[explorer_select];
                sprite_explorer[explorer_select].pushSprite(-rotate_count, status_bar_height + 16 * explorer_select);
            }
        }
        else
        {
            if (to_ms_since_boot(get_absolute_time()) - font_larger_than_tft_wait_time > font_larger_than_tft_last_wait)
            {
                font_larger_than_tft_wait_time = to_ms_since_boot(get_absolute_time());
                if (rotate_count <= (0xffff - 1))
                {
                    sprite_explorer[explorer_select].pushSprite(0, status_bar_height + 16 * explorer_select);
                    rotate_count = 0xffff;
                }
                else
                {
                    rotate_count = 0;
                }
            }
        }
    }
}

void rotate_music_name_player_screen()
{
    if (font_larger_than_tft[player_screen_rotate_num])
    {
        if (font_pixel[player_screen_rotate_num] > (rotate_count + tft.width()))
        {
            if ((to_ms_since_boot(get_absolute_time()) - font_larger_than_tft_wait_time) > font_larger_than_tft_wait_interval)
            {
                font_larger_than_tft_wait_time = to_ms_since_boot(get_absolute_time());
                rotate_count++;
                font_larger_than_tft_pre = font_larger_than_tft[player_screen_rotate_num];
                spr_player[player_screen_rotate_num]->pushSprite(-rotate_count, album_art_height + status_bar_height + 16 * player_screen_rotate_num);
            }
        }
        else
        {
            if ((to_ms_since_boot(get_absolute_time()) - font_larger_than_tft_wait_time) > font_larger_than_tft_last_wait)
            {
                font_larger_than_tft_wait_time = to_ms_since_boot(get_absolute_time());
                if (rotate_count <= (0xffff - 1))
                {
                    spr_player[player_screen_rotate_num]->pushSprite(0, album_art_height + status_bar_height + 16 * player_screen_rotate_num);
                    rotate_count = 0xffff;
                }
                else
                {
                    rotate_count = 0;
                    player_screen_rotate_num++;
                    if (player_screen_rotate_num > 3)
                    {
                        player_screen_rotate_num = 1;
                    }
                }
            }
        }
    }
    else
    {
        player_screen_rotate_num++;
        if (player_screen_rotate_num > 3)
        {
            player_screen_rotate_num = 1;
        }
    }
}

void core1()
{
    // sleep_ms(1000);

    // ADC for battery voltage sensing
    adc_init();
    adc_gpio_init(29);
    adc_select_input(3);

    // tft
    tft.init();
    font_bmp = new bmp_shinonome16();
    tft.setRotation(1);
    tft.fillScreen(TFT_BLACK);

    // display brightess
    pwm_set_gpio_level(TFT_BL, 100);

    // tft.setRotation(0);

    for (int i = 0; i < sizeof(spr_player) / sizeof(spr_player[0]); i++)
    {
        spr_player[i] = new TFT_eSprite(&tft);
        spr_player[i]->setColorDepth(1);
    }

    tft.setTextColor(TFT_WHITE, TFT_BLACK);

    for (int i = 0; i < sizeof(spr_status_bar) / sizeof(*spr_status_bar); i++)
    {
        spr_status_bar[i].setColorDepth(1);
    }
    spr_status_bar[0].createSprite(status_bar_left_length, status_bar_height);
    spr_status_bar[1].createSprite(status_bar_right_length, status_bar_height);

    status_bar_left_update(0);
    get_v_bat();
    status_bar_right_update();

    home_tft();

    tft.setTextColor(TFT_WHITE, TFT_BLACK);

    tft.setCursor(0, 0);
    tft.setTextSize(1);

    init_key();

    apply_dac_settings();

    wait_core1_setup = false;

    if ((!gpio_get(buttons_pin[usb_dac_button1])) || (!gpio_get(buttons_pin[usb_dac_button2])))
    {
        if (dac1->get_digital_filter_num() > 0)
        {
            read_digital_filter(); // core1 reads the card itself
            if (digital_filter >= 0)
            {
                dac1->set_digital_filter(digital_filter);
            }
        }

        home_screen_mode = false;
        player_mode = usb_dac;
        usb_dac_mode = true;
        information_string[2] = dac_data_string[2];
        information_string[3] = "             USB-DAC";
        information_string[4] = "";
        system_bat_time = to_ms_since_boot(get_absolute_time());
        get_v_bat();
        volume = 100;
        playing_mode = playing_mode_normal;
        status_bar_right_update();
        status_bar_left_update(false);
        tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
        information_tft();
    }
    else if (file_exist)
    {
        sleep_ms(10); // wait a bit to avoid uncontrollable when usb is connected
        tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
        home_screen_mode = false;
        load_tag_core1();
        if (get_directory_list->jpeg_file != "")
        {
            jpeg_file_name = music_path + "/" + get_directory_list->jpeg_file;
        }
        else
        {
            jpeg_file_name = "";
        }
        draw_album_art(); // runs on core1 now (was handed to core0)

        music_playing = 1;
        music_playing_pre = 0;
        pause = true;
        pause_time = to_ms_since_boot(get_absolute_time());
        player_screen_mode = true;
        play_start = to_ms_since_boot(get_absolute_time());
        play_update = to_ms_since_boot(get_absolute_time());
        playerScreen();
    }

    while (1)
    {
        if (home_screen_mode)
        {
            uint8_t key = 100;
            if (key_interrupt)
            {
                key = get_key();
                key_interrupt = false;
            }

            if (key < 11)
            {
                switch (key)
                {
                case 1:

                    break;
                case 2:
                    // up
                    home_up();
                    break;
                case 3:

                    break;
                case 4:
                    break;
                case 5:
                    // select
                    home_select();
                    break;
                case 6:

                    break;
                case 7:

                    break;
                case 8:
                    // down
                    home_down();
                    break;
                case 9:

                case 10:

                    break;

                default:
                    break;
                }
            }
        }
        else if (player_mode == player_explorer)
        {
            if (key_interrupt)
            {
                key_num_pre = key_num;
                key_num = get_key();
                key_interrupt = false;
                if (key_num < 11)
                {
                    time_hold = to_ms_since_boot(get_absolute_time());
                    time_hold_multi = time_hold + time_long + time_long_interval;
                    key_long = false;
                    key_count = 0;
                }
                else
                {
                    key_long = false;
                    key_count = 100;
                }
            }

            if (key_num < 11)
            {
                key_long_pre = key_long;
                if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                {
                    key_long = true;
                }
            }

            /*
            key1 : display on/off
            key2 : go upper (long press supported) / volume up (long press supported)
            key3 : change display brightness
            key4 : previous music file / (long press) seek backword (long press supported)
            key5 : select / in folder / pause music / play music
            key6 : next music file / (long) seek forward (long press supported)
            key7 : back
            key8 : go down (long press supported) / volume down (long press supported)
            key9 : show player screen / (long press) go home screen
            key10 : change playing mode
            */

            if ((key_num == 1) && (key_count == 0)) // display on / off
            {
                display_on = !display_on;
                if (display_on)
                {
                    pwm_set_gpio_level(TFT_BL, brightness[brightness_select]);
                    if (player_screen_mode)
                    {
                        playing_time_update();
                    }
                }
                else
                {
                    pwm_set_gpio_level(TFT_BL, 0);
                }
            }
            else if (key_num == 2)
            {
                if (player_screen_mode) // volume up
                {
                    if (key_count == 0)
                    {
                        volume++;
                        if (volume > 100)
                        {
                            volume = 100;
                        }
                        volume_write = 1;
                        status_bar_right_update();
                    }
                    else
                    {
                        if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                        {
                            if (time_hold_multi < to_ms_since_boot(get_absolute_time()))
                            {
                                volume++;
                                if (volume > 100)
                                {
                                    volume = 100;
                                }
                                volume_write = 1;
                                status_bar_right_update();
                                time_hold_multi += time_long_interval;
                            }
                        }
                    }
                }
                else // go upper
                {
                    if (key_count == 0)
                    {
                        explorer_up();
                    }
                    else
                    {
                        if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                        {
                            if (time_hold_multi < to_ms_since_boot(get_absolute_time()))
                            {
                                explorer_up();
                                time_hold_multi += time_long_interval;
                            }
                        }
                    }
                }
            }
            else if ((key_num == 3) && (key_count == 0)) // change brightness
            {
                brightness_select++;
                if (brightness_select >= (sizeof(brightness) / sizeof(brightness[0])))
                {
                    brightness_select = 0;
                }
                pwm_set_gpio_level(TFT_BL, brightness[brightness_select]);
            }
            else if ((key_num == 4) && key_long) // seek time
            {
                if (player_screen_mode)
                {
                    if (!seeking)
                    {
                        seeking = true;
                    }
                    if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                    {
                        if (time_hold_multi < to_ms_since_boot(get_absolute_time()))
                        {
                            play_start += seek_step;
                            if (pause)
                            {
                                if ((int)pause_time < play_start)
                                {
                                    play_start = pause_time;
                                }
                            }
                            else
                            {
                                if (play_start > (int)to_ms_since_boot(get_absolute_time()))
                                {
                                    play_start = to_ms_since_boot(get_absolute_time());
                                }
                            }
                            playing_time_update();
                            time_hold_multi += time_long_interval;
                        }
                    }
                }
            }
            else if ((key_num_pre == 4) && (key_num >= (num_keys + 1)) && key_long_pre) // seek
            {
                key_num_pre = key_num;
                seek = true;
                while (seek)
                {
                }
                seeking = false;
            }

            else if ((key_num_pre == 4) && (key_num >= (num_keys + 1)))
            {
                key_num_pre = key_num;
                if (player_screen_mode) // previous music file
                {
                    music_playing = 0;
                    music_playing_pre = 1;

                    let_music_stop = true;

                    while (let_music_stop)
                    {
                    }
                    pause = false;

                    if ((music_select - 1) < 0)
                    {
                        music_select = musics.size() - 1;
                    }
                    else
                    {
                        music_select--;
                    }

                    string file_name = musics[music_select];
                    if (is_audio_file(file_name))
                    {
                        load_tag_core1();
                        music_playing = 1;
                        music_playing_pre = 0;
                        player_screen_mode = true;
                        play_start = to_ms_since_boot(get_absolute_time());
                        play_update = to_ms_since_boot(get_absolute_time());
                        rotate_count = 0xffff - 1;
                        player_screen_rotate_num = 1;
                        status_bar_left_update(1);
                        if (player_screen_mode)
                        {
                            draw_album_art(); // runs on core1 now (was handed to core0)

                            playerScreen();
                        }
                    }
                }
            }
            else if ((key_num == 4) && (key_count == 0)) // back
            {
                if (!player_screen_mode)
                {
                    exploer_out();
                }
            }
            else if ((key_num == 5) && !key_long_pre && key_long) //
            {
                if (player_screen_mode) // go back
                {
                    player_screen_to_explorer();
                }
            }
            else if ((key_num_pre == 5) && (key_num >= (num_keys + 1)) && key_long_pre)
            {
                key_num_pre = (num_keys + 1);
                key_long = false;
            }
            else if ((key_num_pre == 5) && (key_num >= (num_keys + 1)))
            {
                key_num_pre = key_num;
                if (player_screen_mode)
                {
                    if (music_playing)
                    {
                        if (pause) // play
                        {
                            get_music_file_data();
                            pause = false;
                            play_start = to_ms_since_boot(get_absolute_time()) - (pause_time - play_start);
                            status_bar_left_update(1);
                        }
                        else // pause
                        {
                            pause = true;
                            pause_time = to_ms_since_boot(get_absolute_time());
                            status_bar_left_update(0);
                        }
                    }
                    else // play
                    {
                        music_playing = 1;
                        play_start = to_ms_since_boot(get_absolute_time());
                        status_bar_left_update(1);
                    }
                }
                else // select / in folder
                {
                    explorer_in();
                }
            }
            else if ((key_num == 6) && key_long) // seek time
            {
                if (player_screen_mode)
                {
                    if (!seeking)
                    {
                        seeking = true;
                    }
                    if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                    {
                        if (time_hold_multi < to_ms_since_boot(get_absolute_time()))
                        {
                            play_start -= seek_step;
                            uint32_t duration4seek = 300; // set 300 for unknown duration music file
                            if (duration != 0)
                            {
                                duration4seek = duration;
                            }
                            int playing_time_now;
                            if (pause)
                            {
                                playing_time_now = (int)((pause_time - play_start));
                            }
                            else
                            {
                                playing_time_now = (int)((to_ms_since_boot(get_absolute_time()) - play_start));
                            }
                            if (playing_time_now > duration4seek * 1000)
                            {
                                play_start += playing_time_now - duration4seek * 1000;
                            }
                            playing_time_update();
                            time_hold_multi += time_long_interval;
                        }
                    }
                }
            }
            else if ((key_num_pre == 6) && (key_num >= (num_keys + 1)) && key_long_pre) // seek
            {
                key_num_pre = key_num;
                seek = true;
                while (seek)
                {
                }
                seeking = false;
            }
            else if ((key_num_pre == 6) && (key_num >= (num_keys + 1)))
            {
                if (player_screen_mode) // next music file
                {
                    key_num_pre = key_num;

                    if (playing_mode == playing_mode_repeat_all)
                    {
                        repeat_next =true;
                        music_playing = 0;
                        music_playing_pre = 1;

                        let_music_stop = true;

                        while (let_music_stop)
                        {
                        }
                        pause = false;

                        music_playing = 1;
                        music_playing_pre = 0;

                        while(music_playing_pre == 0)
                        {
                        }

                        while(repeat_next)
                        {
                        }

                        draw_album_art();
                        playerScreen();

                        player_screen_mode = true;
                        play_start = to_ms_since_boot(get_absolute_time());
                        play_update = to_ms_since_boot(get_absolute_time());

                        rotate_count = 0xffff - 1;
                        player_screen_rotate_num = 1;
                        status_bar_left_update(1);
                    }
                    else
                    {
                        music_playing = 0;
                        music_playing_pre = 1;

                        let_music_stop = true;

                        while (let_music_stop)
                        {
                        }
                        pause = false;
                        if ((music_select) < (musics.size() - 1))
                        {
                            music_select++;
                        }
                        else
                        {
                            music_select = 0;
                        }
                        string file_name = musics[music_select];
                        if (is_audio_file(file_name))
                        {
                            load_tag_core1();
                            music_playing = 1;
                            music_playing_pre = 0;
                            player_screen_mode = true;
                            play_start = to_ms_since_boot(get_absolute_time());
                            play_update = to_ms_since_boot(get_absolute_time());

                            rotate_count = 0xffff - 1;
                            player_screen_rotate_num = 1;
                            status_bar_left_update(1);
                            if (player_screen_mode)
                            {
                                draw_album_art(); // runs on core1 now (was handed to core0)

                                playerScreen();
                            }
                        }
                    }
                }
            }
            else if ((key_num == 7) && (key_count == 0)) // back
            {
                if (player_screen_mode)
                {
                    player_screen_to_explorer();
                }
                else
                {
                    exploer_out();
                }
            }
            else if (key_num == 8)
            {
                if (player_screen_mode) // volume down
                {
                    if (key_count == 0)
                    {
                        if (volume != 0)
                        {
                            volume--;
                            volume_write = 1;
                            status_bar_right_update();
                        }
                    }
                    else
                    {
                        if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                        {
                            if (time_hold_multi < to_ms_since_boot(get_absolute_time()))
                            {
                                if (volume != 0)
                                {
                                    volume--;
                                    volume_write = 1;
                                    status_bar_right_update();
                                }
                                time_hold_multi += time_long_interval;
                            }
                        }
                    }
                }
                else // go down
                {
                    if (key_count == 0)
                    {
                        explorer_down();
                    }
                    else
                    {
                        if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                        {
                            if (time_hold_multi < to_ms_since_boot(get_absolute_time()))
                            {
                                explorer_down();
                                time_hold_multi += time_long_interval;
                            }
                        }
                    }
                }
            }
            else if ((key_num == 9) && !key_long_pre && key_long) // go home screen
            {
                key_long = false;
                home_screen_mode = true;
                key_num = 100;
                key_num_pre = 0;
                player_mode = player_explorer;
                player_select = 0;
                explorer_select = 0;
                key_count = 100;
                player_screen_mode = false;
                music_playing = 0;
                music_playing_pre = 0;
                delete get_directory_list;

                tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
                home_tft();
            }
            else if ((key_num_pre == 9) && (key_num >= (num_keys + 1))) // show player screen
            {
                key_num_pre = key_num;
                if (!player_screen_mode)
                {
                    player_screen_mode = true;
                    rotate_count = 0xffff - 1;
                    player_screen_rotate_num = 1;
                    tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
                    playerScreen();
                    jpeg_file_size_pre = 0;
                }
                else
                {
                    playerScreen();
                }
            }
            else if ((key_num == 10) && (key_count == 0)) // change playing mode
            {
                playing_mode++;
                playing_mode %= playing_mode_num;
                playing_mode_write = true;
                status_bar_left_update(!pause);
            }

            if (key_num < 11)
            {
                key_count++;
            }

            if (player_screen_mode) // update battery voltage and playing time
            {
                if (music_playing)
                {
                    if ((to_ms_since_boot(get_absolute_time()) - play_update > 1000))
                    {
                        play_update = to_ms_since_boot(get_absolute_time());
                        if (!pause)
                        {
                            get_v_bat();
                            if (!seeking)
                            {
                                playing_time_update();
                            }
                        }
                    }
                }
            }

            if (play_time_update)
            {
                get_v_bat();
                if (!seeking)
                {
                    playing_time_update();
                }
                play_time_update = false;
            }

            if (display_on)
            {
                if (!player_screen_mode) // rotate file name (explorer)
                {
                    rotate_file_name_explorer();
                }

                if (player_screen_mode) // rotate music name (player screen)
                {
                    rotate_music_name_player_screen();
                }
            }
        }
        else if (player_mode == player_system) // system
        {
            uint8_t key = 100;
            if (key_interrupt)
            {
                key = get_key();
                key_interrupt = false;
            }

            if ((key == 3) || (key == 2))
            {
                reboot_count = to_ms_since_boot(get_absolute_time());
            }
            else if (key == 11)
            {
                if (system_first_time)
                {
                    system_first_time = false;
                }
                else
                {
                    home_screen_mode = true;
                    for (int i = 4; i < sizeof(information_string) / sizeof(information_string[0]); i++)
                    {
                        information_string[i] = "";
                    }
                    tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
                    home_tft();
                }
            }
            else
            {
                if ((int)((int)to_ms_since_boot(get_absolute_time()) - (int)reboot_count) > 1000) // flash mode
                {
                    for (int i = 0; i < sizeof(information_string) / sizeof(information_string[0]); i++)
                    {
                        information_string[i] = "";
                    }
                    information_string[3] = "           Flash mode";
                    information_tft();
                    sleep_ms(1000);
                    reset_usb_boot(0, 0);
                }

                if ((to_ms_since_boot(get_absolute_time()) - system_bat_time) > 1000) // update voltage
                {
                    system_bat_time = to_ms_since_boot(get_absolute_time());
                    get_v_bat();
                    status_bar_right_update();
                    get_v_bat_2();
                    information_string[6] = "         Bat = " + v_bat_string;
                    information_tft();
                }
            }
        }
        else if (usb_dac_mode)
        {
            static int uac_bit_pre = 0;
            static int uac_freq_pre = 0;
            if ((uac_bit_pre != bit_uac2) || (uac_freq_pre != freq_uac2))
            {
                uac_bit_pre = bit_uac2;
                uac_freq_pre = freq_uac2;
                if ((bit_uac2 < 0) || (freq_uac2 < 0))
                {
                    information_string[5] = "        No Enough Memory";
                    information_tft();
                    status_bar_left_update(false);                    
                }
                else if ((bit_uac2 != 0) || (freq_uac2 != 0))
                {
                    information_string[5] = "        " + to_string(bit_uac2) + "bit / " + to_string(freq_uac2) + "Hz";
                    information_tft();
                    status_bar_left_update(true);
                }else
                {
                    information_string[5] = "";
                    information_tft();
                    status_bar_left_update(false);
                }
            }

            if ((to_ms_since_boot(get_absolute_time()) - system_bat_time) > 100000) // update voltage
            {
                system_bat_time = to_ms_since_boot(get_absolute_time());
                if (display_on)
                {
                    get_v_bat();
                    status_bar_right_update();
                }
            }

            if (key_interrupt)
            {
                key_num_pre = key_num;
                key_num = get_key();
                key_interrupt = false;
                if (key_num < 11)
                {
                    time_hold = to_ms_since_boot(get_absolute_time());
                    time_hold_multi = time_hold + time_long + time_long_interval;
                    key_long = false;
                    key_count = 0;
                }
                else
                {
                    key_long = false;
                    key_count = 100;
                }
            }

            if (key_num < 11)
            {
                key_long_pre = key_long;
                if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                {
                    key_long = true;
                }
            }

            if ((key_num == 1) && (key_count == 0)) // display on / off
            {
                display_on = !display_on;
                if (display_on)
                {
                    pwm_set_gpio_level(TFT_BL, brightness[brightness_select]);
                    if (player_screen_mode)
                    {
                        playing_time_update();
                    }
                }
                else
                {
                    pwm_set_gpio_level(TFT_BL, 0);
                }
            }
            else if ((key_num == 2) || (key_num == 8)) // volume up / down (long press repeats)
            {
                bool step = (key_count == 0);
                if (!step && ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long) &&
                    (time_hold_multi < to_ms_since_boot(get_absolute_time())))
                {
                    step = true;
                    time_hold_multi += time_long_interval;
                }
                if (step)
                {
                    if ((key_num == 2) && (volume < 100))
                    {
                        volume++;
                    }
                    else if ((key_num == 8) && (volume > 0))
                    {
                        volume--;
                    }
                    if (display_on)
                    {
                        status_bar_right_update();
                    }
                }
            }

            if (key_num < 11)
            {
                key_count++;
            }
        }
        else if (player_mode == dac) // dac setting
        {
            if ((to_ms_since_boot(get_absolute_time()) - system_bat_time) > 1000) // update voltage
            {
                system_bat_time = to_ms_since_boot(get_absolute_time());
                get_v_bat();
                status_bar_right_update();
            }

            if (key_interrupt)
            {
                key_num_pre = key_num;
                key_num = get_key();
                key_interrupt = false;
                if (key_num < 11)
                {
                    time_hold = to_ms_since_boot(get_absolute_time());
                    time_hold_multi = time_hold + time_long + time_long_interval;
                    key_long = false;
                    key_count = 0;
                }
                else
                {
                    key_long = false;
                    key_count = 100;
                }
            }

            if (key_num < 11)
            {
                key_long_pre = key_long;
                if ((to_ms_since_boot(get_absolute_time()) - time_hold) > time_long)
                {
                    key_long = true;
                }
            }

            if ((key_num == 2) || (key_num == 8) || (key_num == 4) || (key_num == 6))
            {
                // first press, then repeat while held (after 500 ms, every 100 ms)
                bool step_now = (key_count == 0);
                uint32_t now = to_ms_since_boot(get_absolute_time());
                if (!step_now && ((now - time_hold) > time_long) && (time_hold_multi < now))
                {
                    step_now = true;
                    time_hold_multi += time_long_interval;
                }
                if (step_now)
                {
                    if (key_num == 2)
                    {
                        if (dac_menu_sel > 0)
                        {
                            dac_menu_sel--;
                            dac_menu_draw();
                        }
                    }
                    else if (key_num == 8)
                    {
                        if (dac_menu_sel + 1 < dac_menu_item_num())
                        {
                            dac_menu_sel++;
                            dac_menu_draw();
                        }
                    }
                    else if (dac_menu_item_num() > 0)
                    {
                        // value step grows the longer the key is held
                        uint32_t held = now - time_hold;
                        int step = (held > 3000) ? 100 : (held > 1500) ? 10 : 1;
                        dac_menu_change((key_num == 6) ? 1 : -1, step);
                    }
                }
            }
            else if (key_num == 11)
            {
            }
            else if (key_num == 100)
            {
            }
            else if (key_count == 0)
            {
                write_digital_filter(); // filter + parameters
                apply_dac_settings();
                home_screen_mode = true;
                for (int i = 0; i < 12; i++)
                {
                    // keep model name / version for the other info screens
                    information_string[i] = ((i == 1) || (i == 4)) ? dac_data_string[i] : "";
                }
                tft.fillRect(0, status_bar_height, tft.width(), tft.height() - status_bar_height, TFT_BLACK);
                home_tft();
            }

            if (key_num < 11)
            {
                key_count++;
            }

        }

        player_state_service(); // settings are written from this core, not the audio core

        if (status_bar_left_request >= 0)
        {
            int8_t req = status_bar_left_request;
            status_bar_left_request = -1;
            status_bar_left_update(req);
        }

        // finish a picture that was interrupted by a key once the keys are released
        if (player_screen_mode && album_art_incomplete && !player_screen_update && !key_interrupt)
        {
            bool any_key = false;
            for (int k = 0; k < num_keys; k++)
            {
                if (!gpio_get(buttons_pin[k]))
                {
                    any_key = true;
                }
            }
            if (!any_key)
            {
                draw_album_art();
                playerScreen();
            }
        }

        if (player_screen_mode && player_screen_update)
        {
            player_screen_update = false;
            draw_album_art();
            playerScreen();
        }
    }
}

void draw_album_art()
{
    album_art_incomplete = false;
    // take a consistent snapshot of the track state; core0 may switch
    // tracks while we are decoding the picture
    recursive_mutex_enter_blocking(&track_mutex);
    string jpeg_name = jpeg_file_name;
    string music_filename = "";
    uint32_t cover_offset = 0;
    uint32_t cover_size = 0;
    if (!musics.empty() && music_select < musics.size())
    {
        music_filename = music_path + "/" + musics[music_select];
    }
    if (pico_tag1)
    {
        cover_offset = pico_tag1->cover_art_offset;
        cover_size = pico_tag1->cover_art_size;
    }
    recursive_mutex_exit(&track_mutex);

    uint32_t jpeg_file_size = 0;

    if (!TJpgDec)
    {
        TJpgDec = new TJpg_Decoder();
    }
    TJpgDec->setJpgScale(8);
    TJpgDec->setCallback(tft_output);

    if (jpeg_name != "")
    {
        uint16_t w = 0, h = 0;

        FIL file_jpeg;
        if (f_open(&file_jpeg, jpeg_name.c_str(), FA_READ | FA_OPEN_EXISTING) == FR_OK)
        {
            jpeg_file_size = f_size(&file_jpeg);
            f_close(&file_jpeg);
        }

        if (jpeg_file_size != jpeg_file_size_pre)
        {
            TJpgDec->getSdJpgSize(&w, &h, jpeg_name.c_str());

            w_jpeg = w;
            h_jpeg = h;

            if (w != 0)
            {
                album_art(jpeg_name, false);
            }
        }
    }
    else if ((music_filename != "") && (cover_size > 0))
    {
        uint16_t w = 0, h = 0;
        uint32_t art_offset = get_cover_offset(music_filename, cover_offset);
        if (art_offset >= cover_offset)
        {
            jpeg_file_size = cover_size - (art_offset - cover_offset);

            if (jpeg_file_size != jpeg_file_size_pre)
            {
                TJpgDec->getSdAudioJpgSize(&w, &h, music_filename.c_str(), art_offset, jpeg_file_size);
                w_jpeg = w;
                h_jpeg = h;
                if (w != 0)
                {
                    album_art(music_filename, true, art_offset, jpeg_file_size);
                }
            }
        }
    }
    else
    {
        // no picture: clear the art area once
        if (jpeg_file_size_pre != 0)
        {
            tft.fillRect(0, status_bar_height, tft.width(), album_art_height, TFT_BLACK);
        }
    }

    if (TJpgDec)
    {
        delete TJpgDec;
        TJpgDec = NULL;
    }

    // an interrupted picture is drawn again later (see the core1 loop)
    jpeg_file_size_pre = album_art_incomplete ? 0 : jpeg_file_size;
}
