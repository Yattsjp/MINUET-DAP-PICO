#pragma GCC optimize("O2")

#include "AudioGeneratorM4A.h"

#include <cstdlib>
#include <cstring>

#include "alac/ALACDecoder.h"
#include "alac/ALACBitUtilities.h"
extern "C" {
#include "libhelix-aac/aacdec.h"
}

bool AudioGeneratorM4A::SourceReader::read_at(uint64_t off, void *buf, uint32_t len)
{
    if (!f || off + len > f->getSize())
    {
        return false;
    }
    if (f->getPos() != (uint32_t)off && !f->seek((int32_t)off, SEEK_SET))
    {
        return false;
    }
    uint8_t *p = (uint8_t *)buf;
    uint32_t done = 0;
    while (done < len)
    {
        uint32_t n = f->read(p + done, len - done);
        if (n == 0)
        {
            return false;
        }
        done += n;
    }
    return true;
}

uint64_t AudioGeneratorM4A::SourceReader::size()
{
    return f ? f->getSize() : 0;
}

AudioGeneratorM4A::AudioGeneratorM4A()
{
    running = false;
    file = nullptr;
    output = nullptr;
}

AudioGeneratorM4A::~AudioGeneratorM4A()
{
    release();
}

void AudioGeneratorM4A::release()
{
    if (alac)
    {
        delete alac;
        alac = nullptr;
    }
    if (aac)
    {
        AACFreeDecoder((HAACDecoder)aac);
        aac = nullptr;
    }
    free(pcm);
    pcm = nullptr;
    free(in);
    in = nullptr;
    in_cap = 0;
    frame_n = frame_pos = 0;
    lr_n = lr_pos = 0;
}

bool AudioGeneratorM4A::begin(AudioFileSource *source, AudioOutput *out)
{
    release();
    running = false;
    if (!source || !out || !source->isOpen())
    {
        return false;
    }
    file = source;
    output = out;
    rd.f = source;
    if (!mp4_parse(rd, trk))
    {
        return false;
    }

    if (trk.codec == Mp4Track::codec_alac)
    {
        alac = new ALACDecoder();
        if (!alac || alac->Init(trk.config, trk.config_len) != 0 || alac->mConfig.frameLength == 0 ||
            alac->mConfig.frameLength > 16384)
        {
            release();
            return false;
        }
    }
    else if (trk.codec == Mp4Track::codec_aac)
    {
        // AAC-LC only: this Helix build has no SBR (HE-AAC)
        if (trk.aac_object_type != 2 || trk.channels == 0 || trk.channels > 2)
        {
            return false;
        }
        aac = AACInitDecoder();
        pcm = (int16_t *)malloc(1024 * 2 * sizeof(int16_t));
        if (!aac || !pcm)
        {
            release();
            return false;
        }
        AACFrameInfo fi;
        memset(&fi, 0, sizeof(fi));
        fi.nChans = trk.channels;
        fi.sampRateCore = trk.sample_rate;
        fi.profile = AAC_PROFILE_LC;
        if (AACSetRawBlockParams((HAACDecoder)aac, 0, &fi) != 0)
        {
            release();
            return false;
        }
        pcm_ch = trk.channels;
    }
    else
    {
        return false;
    }

    in_cap = trk.max_sample_size + 16;
    in = (uint8_t *)malloc(in_cap);
    if (!in)
    {
        release();
        return false;
    }
    smp.begin(&rd, &trk);
    skip = trk.skip_frames;
    output->SetRate(trk.sample_rate);
    output->SetBitsPerSample(trk.bits);
    running = true;
    return true;
}

// decode the next sample (frame) into the decoder's buffer
bool AudioGeneratorM4A::decode_next()
{
    uint64_t off;
    uint32_t size;
    while (smp.next(&off, &size))
    {
        if (size > in_cap || !rd.read_at(off, in, size))
        {
            continue; // broken sample: skip it
        }
        if (alac)
        {
            BitBuffer bb;
            BitBufferInit(&bb, in, size);
            uint32_t n = 0;
            uint32_t ch = trk.channels > 1 ? 2 : 1;
            if (alac->Decode(&bb, nullptr, alac->mConfig.frameLength, ch, &n) != 0 || n == 0)
            {
                continue;
            }
            frame_n = n;
            frame_pos = 0;
        }
        else
        {
            unsigned char *p = in;
            int left = (int)size;
            if (AACDecode((HAACDecoder)aac, &p, &left, pcm) != 0)
            {
                continue;
            }
            AACFrameInfo info;
            AACGetLastFrameInfo((HAACDecoder)aac, &info);
            if (info.nChans <= 0)
            {
                continue;
            }
            pcm_ch = info.nChans;
            frame_n = info.outputSamps / info.nChans;
            frame_pos = 0;
        }
        // encoder delay at the start of the track
        if (skip)
        {
            uint32_t s = skip < frame_n ? skip : frame_n;
            frame_pos = s;
            skip -= s;
            if (frame_pos >= frame_n)
            {
                continue;
            }
        }
        return true;
    }
    return false;
}

bool AudioGeneratorM4A::loop()
{
    while (running)
    {
        // ALAC: the piece converted from the decoder buffer
        if (lr_pos < lr_n)
        {
            uint32_t w = audio_out_write_s32(lr + lr_pos * 2, lr_n - lr_pos);
            lr_pos += w;
            if (lr_pos < lr_n)
            {
                break; // output is full, come back later
            }
            continue;
        }
        if (frame_pos < frame_n)
        {
            if (alac)
            {
                uint32_t n = frame_n - frame_pos;
                n = n > 256 ? 256 : n;
                alac->GetSamples(frame_pos, n, lr);
                frame_pos += n;
                lr_n = n;
                lr_pos = 0;
            }
            else
            {
                uint32_t w = audio_out_write_s16(pcm + frame_pos * pcm_ch, frame_n - frame_pos, pcm_ch);
                frame_pos += w;
                if (frame_pos < frame_n)
                {
                    break;
                }
            }
            continue;
        }
        if (!decode_next())
        {
            running = false;
            break;
        }
    }
    file->loop();
    return running;
}

bool AudioGeneratorM4A::stop()
{
    running = false;
    release();
    if (output)
    {
        output->stop();
    }
    return true;
}

bool AudioGeneratorM4A::seek_ms(uint32_t ms)
{
    if (!running || trk.sample_delta == 0 || trk.sample_rate == 0)
    {
        return false;
    }
    uint64_t frame = (uint64_t)ms * trk.sample_rate / 1000 + trk.skip_frames;
    uint32_t sample = (uint32_t)(frame / trk.sample_delta);
    frame_n = frame_pos = 0;
    lr_n = lr_pos = 0;
    skip = 0;
    if (aac)
    {
        AACFlushCodec((HAACDecoder)aac);
    }
    return smp.seek_sample(sample);
}
