/*
 * AudioOutputPico : ESP8266Audio output that feeds the audio_out engine.
 * Used by the MP3 / AAC / Opus generators (16-bit output).
 */
#pragma once

#include "AudioOutput.h"
#include "audio_out.h"

class AudioOutputPico : public AudioOutput
{
public:
    AudioOutputPico() { bps = 16; channels = 2; hertz = 44100; }
    virtual ~AudioOutputPico() override {}

    virtual bool SetRate(int hz) override { hertz = hz; return true; }
    virtual bool SetBitsPerSample(int bits) override { bps = bits; return true; }
    virtual bool SetChannels(int ch) override { channels = ch; return true; }
    // volume is handled by audio_out_set_gain()
    virtual bool SetGain(float f) override { (void)f; return true; }
    virtual bool begin() override { count = 0; return true; }

    virtual bool ConsumeSample(int16_t sample[2]) override
    {
        if (count == batch_frames)
        {
            push();
            if (count == batch_frames)
            {
                return false;
            }
        }
        MakeSampleStereo16(sample);
        batch[count * 2 + 0] = sample[0];
        batch[count * 2 + 1] = sample[1];
        count++;
        if (count == batch_frames)
        {
            push();
        }
        return true;
    }

    virtual bool loop() override { push(); return true; }

    // natural end / stop: keep what is already queued, push the rest. The
    // last partial period stays in the ring so the next track continues it
    // without a gap (audio_out_flush() is called when playback really ends).
    virtual bool stop() override
    {
        // the ring drains at the playback rate, 64 frames take < 2 ms
        absolute_time_t until = make_timeout_time_ms(50);
        push();
        while (count && !time_reached(until))
        {
            push();
        }
        count = 0;
        return true;
    }

    // drop everything (track skipped by the user)
    void discard() { count = 0; }

private:
    static const uint32_t batch_frames = 64;
    int16_t batch[batch_frames * 2];
    uint32_t count = 0;

    void push()
    {
        if (count == 0)
        {
            return;
        }
        uint32_t n = audio_out_write_s16(batch, count, 2);
        if (n == 0)
        {
            return;
        }
        if (n < count)
        {
            for (uint32_t i = 0; i < (count - n) * 2; i++)
            {
                batch[i] = batch[n * 2 + i];
            }
        }
        count -= n;
    }
};
