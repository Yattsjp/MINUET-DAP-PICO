/*
 * AudioGeneratorFLACPico
 *
 * FLAC player that hands whole decoded blocks to the audio_out engine
 * (no per-sample virtual calls) and keeps the full 24-bit resolution.
 * Supports 16 / 24 bit, mono / stereo, up to 192 kHz.
 *
 * Based on AudioGeneratorFLAC (C) 2017 Earle F. Philhower, III, GPLv3
 */
#pragma once

#include "AudioGenerator.h"
#include "audio_out.h"
extern "C" {
#include "libflac/FLAC/stream_decoder.h"
};

class AudioGeneratorFLACPico : public AudioGenerator
{
public:
    AudioGeneratorFLACPico();
    virtual ~AudioGeneratorFLACPico() override;
    virtual bool begin(AudioFileSource *source, AudioOutput *output) override;
    virtual bool loop() override;
    virtual bool stop() override;
    virtual bool isRunning() override { return running; }

    uint32_t getSampleRate() const { return sampleRate; }

    // Offset of the first audio frame (from the tag reader). When set, the
    // decoder is given only the STREAMINFO block and then the audio frames:
    // other metadata (e.g. a 1 MB embedded picture) is not read at all, so
    // the track starts without a delay (gapless playback).
    void setAudioStart(uint32_t offset) { audioStart = offset; }
    uint32_t getBitsPerSample() const { return bitsPerSample; }

private:
    FLAC__StreamDecoder *flac = nullptr;
    uint32_t channels = 0;
    uint32_t sampleRate = 0;
    uint32_t bitsPerSample = 0;

    const FLAC__int32 *buff[2] = {nullptr, nullptr};
    uint32_t buffPtr = 0;
    uint32_t buffLen = 0;

    uint32_t audioStart = 0;
    uint8_t header[42];       // "fLaC" + STREAMINFO block (flagged as last)
    uint32_t headerLen = 0;
    uint32_t headerPos = 0;

    static FLAC__StreamDecoderReadStatus read_cb(const FLAC__StreamDecoder *, FLAC__byte buffer[], size_t *bytes, void *ctx);
    static FLAC__StreamDecoderSeekStatus seek_cb(const FLAC__StreamDecoder *, FLAC__uint64 offset, void *ctx);
    static FLAC__StreamDecoderTellStatus tell_cb(const FLAC__StreamDecoder *, FLAC__uint64 *offset, void *ctx);
    static FLAC__StreamDecoderLengthStatus length_cb(const FLAC__StreamDecoder *, FLAC__uint64 *length, void *ctx);
    static FLAC__bool eof_cb(const FLAC__StreamDecoder *, void *ctx);
    static FLAC__StreamDecoderWriteStatus write_cb(const FLAC__StreamDecoder *, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *ctx);
    static void metadata_cb(const FLAC__StreamDecoder *, const FLAC__StreamMetadata *, void *) {}
    static void error_cb(const FLAC__StreamDecoder *, FLAC__StreamDecoderErrorStatus, void *) {}
};
