// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * FLAC playback with libFLAC (BSD). Decoded blocks go to the output ring
 * as they are (planar, full resolution: 16 / 24 bit, up to 192 kHz).
 *
 * set_audio_start(): when the offset of the first audio frame is known (from
 * the tag reader), libFLAC is given only the STREAMINFO block followed by the
 * audio, so large embedded pictures are not read at all.
 */
#pragma once

#include <cstddef>

#include "audio_decoder.h"
#include "audio_out.h"
extern "C" {
#include "libflac/FLAC/stream_decoder.h"
}

class FlacDecoder : public AudioDecoder
{
public:
    ~FlacDecoder() override;
    bool begin(SdSource *source) override;
    bool loop() override;
    void stop() override;
    void discard() override { pend_len = pend_pos = 0; }

    void set_audio_start(uint32_t offset) { audio_start = offset; }

private:
    FLAC__StreamDecoder *dec = nullptr;

    // decoded block not yet in the ring (libFLAC keeps it valid until the
    // next process call)
    const FLAC__int32 *pend[2] = {nullptr, nullptr};
    uint32_t pend_len = 0, pend_pos = 0;
    uint32_t pend_bits = 16;
    bool finished = false;

    uint32_t audio_start = 0;
    uint8_t head[42]; // "fLaC" + STREAMINFO, marked as the last metadata block
    uint32_t head_len = 0, head_pos = 0;

    void free_decoder();

    static FLAC__StreamDecoderReadStatus on_read(const FLAC__StreamDecoder *, FLAC__byte *buf, size_t *len, void *self);
    static FLAC__StreamDecoderSeekStatus on_seek(const FLAC__StreamDecoder *, FLAC__uint64 pos, void *self);
    static FLAC__StreamDecoderTellStatus on_tell(const FLAC__StreamDecoder *, FLAC__uint64 *pos, void *self);
    static FLAC__StreamDecoderLengthStatus on_length(const FLAC__StreamDecoder *, FLAC__uint64 *len, void *self);
    static FLAC__bool on_eof(const FLAC__StreamDecoder *, void *self);
    static FLAC__StreamDecoderWriteStatus on_write(const FLAC__StreamDecoder *, const FLAC__Frame *frame,
                                                   const FLAC__int32 *const data[], void *self);
    static void on_meta(const FLAC__StreamDecoder *, const FLAC__StreamMetadata *, void *) {}
    static void on_error(const FLAC__StreamDecoder *, FLAC__StreamDecoderErrorStatus, void *) { errors++; }

public:
    static volatile uint32_t errors; // decoding errors (lost sync, CRC), for the System screen
    static volatile uint32_t max_block; // largest block size of the last track (STREAMINFO)
    static volatile bool out_of_memory; // the last track could not get its block buffers
};
