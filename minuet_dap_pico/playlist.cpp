// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#include "playlist.h"

#include "ff.h"
#include "heap_util.h"

#include <cstdint>

using std::string;
using std::vector;

static const size_t playlist_max_tracks = 2000;
// (the decoders have a heap of their own: this is for the rest of the player)
static const size_t playlist_heap_reserve = 10 * 1024;

static string lower_ext(const string &name)
{
    size_t p = name.find_last_of('.');
    if (p == string::npos || p + 1 >= name.size())
    {
        return "";
    }
    string e = name.substr(p + 1);
    for (char &c : e)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = (char)(c - 'A' + 'a');
        }
    }
    return e;
}

bool is_playlist_name(const string &name)
{
    string e = lower_ext(name);
    return e == "m3u" || e == "m3u8";
}

static bool is_audio_ext(const string &name)
{
    string e = lower_ext(name);
    return e == "flac" || e == "wav" || e == "mp3" || e == "aac" || e == "opus" || e == "m4a" || e == "m4b";
}

string path_dir(const string &path)
{
    size_t p = path.find_last_of('/');
    return (p == string::npos || p == 0) ? "/" : path.substr(0, p);
}

string path_name(const string &path)
{
    size_t p = path.find_last_of('/');
    return (p == string::npos) ? path : path.substr(p + 1);
}

// "/a/./b/../c" -> "a/c" (no leading '/'); false if it leaves the card
static bool normalize(const string &abs, string &out)
{
    vector<string> parts;
    size_t i = 0;
    while (i <= abs.size())
    {
        size_t j = abs.find('/', i);
        if (j == string::npos)
        {
            j = abs.size();
        }
        string part = abs.substr(i, j - i);
        if (part == "..")
        {
            if (parts.empty())
            {
                return false;
            }
            parts.pop_back();
        }
        else if (!part.empty() && part != ".")
        {
            parts.push_back(part);
        }
        i = j + 1;
    }
    out.clear();
    for (size_t k = 0; k < parts.size(); k++)
    {
        if (k)
        {
            out += '/';
        }
        out += parts[k];
    }
    return !out.empty();
}

bool playlist_load(const string &file, vector<string> &tracks)
{
    tracks.clear();
    FIL f;
    if (f_open(&f, file.c_str(), FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        return false;
    }
    const string base = path_dir(file);
    static char line[512];
    bool first = true;
    while (f_gets(line, sizeof(line), &f))
    {
        string s = line;
        if (first && s.size() >= 3 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF)
        {
            s.erase(0, 3); // UTF-8 BOM
        }
        first = false;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t'))
        {
            s.pop_back();
        }
        size_t lead = s.find_first_not_of(" \t");
        if (lead == string::npos)
        {
            continue;
        }
        s.erase(0, lead);
        if (s[0] == '#' || s.find("://") != string::npos)
        {
            continue; // comment, #EXTINF, stream URL
        }
        for (char &c : s)
        {
            if (c == '\\')
            {
                c = '/';
            }
        }
        if (s.size() >= 2 && s[1] == ':')
        {
            s.erase(0, 2); // "D:/Music/..." -> "/Music/..." on this card
        }
        if (!is_audio_ext(s))
        {
            continue;
        }
        string abs = (s[0] == '/') ? s : ((base == "/") ? "/" + s : base + "/" + s);
        string track;
        if (!normalize(abs, track))
        {
            continue;
        }
        if ((tracks.size() >= playlist_max_tracks) || (heap_free() < playlist_heap_reserve + track.size() + 64))
        {
            break;
        }
        tracks.push_back(track);
    }
    f_close(&f);
    return !tracks.empty();
}
