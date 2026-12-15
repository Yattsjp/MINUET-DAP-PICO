// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Minimal MP4 / M4A demuxer for audio: finds the first sound track (AAC
 * 'mp4a' or Apple Lossless 'alac'), its decoder configuration, the iTunes
 * tags and cover picture, and walks the sample tables without loading them
 * into memory (they can be tens of kB): entries are read in small cached
 * blocks while playing.
 *
 * Portable (no Pico SDK): the file is reached through Mp4Reader.
 */
#pragma once

#include <cstdint>
#include <string>

class Mp4Reader
{
public:
    virtual ~Mp4Reader() {}
    // read exactly len bytes at off; false on error / end of file
    virtual bool read_at(uint64_t off, void *buf, uint32_t len) = 0;
    virtual uint64_t size() = 0;
};

struct Mp4Track
{
    enum Codec
    {
        codec_none,
        codec_aac,
        codec_alac,
    };
    Codec codec = codec_none;

    uint32_t timescale = 0;
    uint64_t duration = 0;  // in timescale units
    uint32_t sample_rate = 0;
    uint16_t channels = 0;
    uint16_t bits = 16;
    int aac_object_type = 0; // 2 = AAC-LC, 5 / 29 = HE-AAC (SBR / PS)

    // AAC: AudioSpecificConfig, ALAC: the whole 'alac' box (Apple's magic cookie)
    uint8_t config[64];
    uint32_t config_len = 0;

    // sample tables (file offsets of the entry arrays)
    uint32_t sample_count = 0;
    uint32_t fixed_sample_size = 0; // stsz sample_size (0: per sample table)
    uint64_t stsz_entries = 0;
    uint32_t max_sample_size = 0;   // largest sample (scanned once)
    uint32_t chunk_count = 0;
    uint64_t stco_entries = 0;
    bool co64 = false;
    uint32_t stsc_count = 0;
    uint64_t stsc_entries = 0;
    uint32_t sample_delta = 0;      // first stts entry (frames per sample)
    uint32_t skip_frames = 0;       // encoder delay from the edit list ('elst')

    // iTunes tags
    std::string title, artist, album, album_artist, track;
    uint64_t cover_offset = 0;
    uint32_t cover_size = 0;

    uint32_t duration_ms() const
    {
        return timescale ? (uint32_t)(duration * 1000 / timescale) : 0;
    }
};

// Parses the 'moov' box (wherever it is in the file). tags_only skips the
// scan for the largest sample.
bool mp4_parse(Mp4Reader &r, Mp4Track &t, bool tags_only = false);

// Sequential access to the samples (frames) of a track.
class Mp4Samples
{
public:
    void begin(Mp4Reader *r, const Mp4Track *t);
    // position on the sample that contains frame `pcm_frame` (seek)
    bool seek_sample(uint32_t sample);
    // next sample: file offset and size; false at the end
    bool next(uint64_t *offset, uint32_t *size);
    uint32_t index() const { return cur; }

private:
    Mp4Reader *rd = nullptr;
    const Mp4Track *tr = nullptr;
    uint32_t cur = 0;          // next sample index
    uint32_t chunk = 0;        // current chunk (0 based)
    uint32_t left_in_chunk = 0;
    uint64_t pos = 0;          // file offset of the next sample
    uint32_t stsc_i = 0;       // current stsc entry
    uint32_t spc = 0;          // samples per chunk of the current entry
    uint32_t next_first = 0;   // first chunk (0 based) of the next stsc entry

    // small caches of table entries
    uint32_t sz_cache[64];
    uint32_t sz_base = 0xFFFFFFFF;
    uint32_t sample_size(uint32_t i);
    uint64_t chunk_offset(uint32_t c);
    bool load_stsc(uint32_t i, uint32_t *first, uint32_t *per);
    bool enter_chunk(uint32_t c);
};
