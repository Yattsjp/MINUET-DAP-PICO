// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Tag reader for .m4a / .m4b (iTunes 'ilst' tags, cover picture, format)
 * on top of the MP4 demuxer.
 */
#pragma once

#include "pico_tag.h"

class m4a_tag : public pico_tag
{
public:
    string codec = ""; // "AAC" / "ALAC"
    uint32_t get_duration(string &audio_file) override;
    void get_tag(string &audio_file) override;
};

bool is_m4a_name(const string &name);
// pico_tag_get_tag() plus .m4a / .m4b
pico_tag *get_tag_any(string &audio_file);
