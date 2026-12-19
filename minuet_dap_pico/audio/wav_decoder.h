// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * WAV (PCM 16 / 24 / 32 bit, mono or stereo). The samples are copied from
 * the file straight into the output ring, only when the ring has room.
 */
#pragma once

#include "audio_decoder.h"

class WavDecoder : public AudioDecoder
{
public:
    // from the tag: sample format and the audio data bytes [start, end)
    void set_format(uint32_t bits, uint32_t channels, uint32_t start, uint32_t end);
    bool begin(SdSource *source) override;
    bool loop() override;
    void stop() override { running = false; }
    // any byte position: moved back to the start of its frame
    bool seek_bytes(uint32_t pos) override;

private:
    uint32_t bits = 16, channels = 2, start = 0, end = 0;
    uint32_t frame_bytes() const { return channels * (bits / 8); }
};
