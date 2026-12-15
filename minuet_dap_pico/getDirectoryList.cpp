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

#include "stdio.h"
#include <vector>
#include <algorithm>
#include "getDirectoryList.h"
#include "heap_util.h"
#include "playlist.h"
using namespace std;

// Modified 2026 (bunashimezy): only playable files, playlists and folders
// are kept, with an upper limit set by the free memory; JPEG / PNG pictures
// are remembered as the folder artwork.
static const size_t dir_max_entries = 3000;
// (the decoders have a heap of their own: this is for the rest of the player)
static const size_t dir_heap_reserve = 8 * 1024;

static string lower_ext(const char *name)
{
    const char *dot = nullptr;
    for (const char *p = name; *p; p++)
    {
        if (*p == '.')
        {
            dot = p;
        }
    }
    string e = dot ? string(dot + 1) : string();
    for (char &c : e)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = (char)(c - 'A' + 'a');
        }
    }
    return e;
}

void getDirectoryList::update()
{
    vector<string>().swap(name_list);
    vector<int>().swap(is_dir);
    jpeg_file = "";
    truncated = false;

    DIR dir;
    FILINFO fno; // not static: both cores may list directories
    if (f_opendir(&dir, path.c_str()) != FR_OK)
    {
        return;
    }

    vector<string> dirs, files;
    string jpg, png;
    while (true)
    {
        if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == 0)
        {
            break;
        }
        if (fno.fname[0] == '.')
        {
            continue; // hidden entries, "._" files of macOS
        }
        if (fno.fattrib & AM_DIR)
        {
            if (fno.fattrib & (AM_HID | AM_SYS))
            {
                continue;
            }
        }
        string e = lower_ext(fno.fname);
        bool audio = (e == "flac" || e == "opus" || e == "wav" || e == "mp3" || e == "aac" || e == "m4a" || e == "m4b");
        bool list = (e == "m3u" || e == "m3u8");
        if (!(fno.fattrib & AM_DIR) && !audio && !list)
        {
            if ((e == "jpg" || e == "jpeg") && (jpg.empty() || jpg > fno.fname))
            {
                jpg = fno.fname;
            }
            else if ((e == "png") && (png.empty() || png > fno.fname))
            {
                png = fno.fname;
            }
            continue;
        }
        if ((dirs.size() + files.size() >= dir_max_entries) || (heap_free() < dir_heap_reserve))
        {
            truncated = true; // the rest of a huge folder is not shown
            break;
        }
        if (fno.fattrib & AM_DIR)
        {
            dirs.push_back(fno.fname);
        }
        else
        {
            files.push_back(fno.fname);
        }
    }
    f_closedir(&dir);

    sort(dirs.begin(), dirs.end());
    sort(files.begin(), files.end());
    name_list.reserve(dirs.size() + files.size());
    is_dir.reserve(dirs.size() + files.size());
    for (auto &d : dirs)
    {
        name_list.push_back(std::move(d));
        is_dir.push_back(1);
    }
    for (auto &f : files)
    {
        name_list.push_back(std::move(f));
        is_dir.push_back(0);
    }
    jpeg_file = !jpg.empty() ? jpg : png;
}
