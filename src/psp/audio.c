#include "app.h"
#include <pspaudio.h>
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>

enum { SAMPLES = 2048 };
static short pcm[2][SAMPLES * 2] __attribute__((aligned(64)));
static sqlite3_blob *stream;
static int channel = -1, offset, buffer;

// One resident theme. PSP audio requires 64-frame padding and cache alignment.
enum { SFX_FRAMES = 44100 / 2 };
static short effects[SOUND_COUNT][PSP_AUDIO_SAMPLE_ALIGN(SFX_FRAMES)] __attribute__((aligned(64)));
static int lengths[SOUND_COUNT];

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_wav(FILE *f, short *out)
{
    unsigned char h[16];
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
        return 0;
    uint32_t remaining = le32(h + 4);
    if (remaining < 4 || remaining > INT32_MAX - 8)
        return 0;
    remaining -= 4;
    int format = 0;
    while (remaining >= 8 && fread(h, 1, 8, f) == 8) {
        uint32_t size = le32(h + 4);
        remaining -= 8;
        if (size > remaining || size + (size & 1) > remaining)
            return 0;
        uint32_t skip = size + (size & 1);
        remaining -= skip;
        if (!memcmp(h, "fmt ", 4)) {
            // PCM, mono, 44.1 kHz, two bytes per frame, 16 bits per sample.
            if (size < 16 || fread(h, 1, 16, f) != 16 ||
                le32(h) != 0x00010001 || le32(h + 4) != 44100 ||
                le32(h + 8) != 88200 || le32(h + 12) != 0x00100002)
                return 0;
            format = 1;
            skip -= 16;
        } else if (!memcmp(h, "data", 4)) {
            if (!format || !size || (size & 1) || size > SFX_FRAMES * sizeof(short) ||
                fread(out, 1, size, f) != size)
                return 0;
            int frames = size / sizeof(short);
            int padded = PSP_AUDIO_SAMPLE_ALIGN(frames);
            memset(out + frames, 0, (padded - frames) * sizeof(short));
            return padded;
        }
        // Editors may add metadata chunks and odd lengths have a pad byte.
        if (skip && fseek(f, skip, SEEK_CUR))
            return 0;
    }
    return 0;
}

static int load_effect(const char *folder, const char *name, short *out)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/%s.wav", folder, name);
    FILE *f = fopen(path, "rb");
    int frames = f ? read_wav(f, out) : 0;
    if (f)
        fclose(f);
    if (!frames) {
        char error[96];
        snprintf(error, sizeof(error), "[Audio] Missing or invalid %.64s", path);
        message(LOG_ONLY_WARNING, error);
    }
    return frames;
}

void audio_load_effects(const char *folder, const char *fallback)
{
    static const char *const names[SOUND_COUNT] = {"move", "open", "back", "flip", "saved"};
    if (!stream)
        audio_stop();
    memset(lengths, 0, sizeof(lengths));
    if (!folder)
        return;
    for (int i = 0; i < SOUND_COUNT; ++i) {
        lengths[i] = load_effect(folder, names[i], effects[i]);
        if (!lengths[i] && fallback)
            lengths[i] = load_effect(fallback, names[i], effects[i]);
    }
}

static void warning(const char *action, int code)
{
    char text[72];
    snprintf(text, sizeof(text), "[Audio] %s (%08x)", action, (unsigned)code);
    message(1, text);
}

void audio_stop(void)
{
    if (stream)
        sqlite3_blob_close(stream);
    stream = NULL;
    offset = 0;
    if (channel >= 0) {
        int rc = sceAudioChRelease(channel);
        if (rc < 0)
            warning("Release failed", rc);
        channel = -1;
    }
}

static int reserve(int samples, int format)
{
    audio_stop();
    channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, samples, format);
    if (channel < 0)
        warning("No channel", channel);
    return channel >= 0;
}

static int submit(const short *data, unsigned bytes)
{
    sceKernelDcacheWritebackRange(data, bytes);
    int rc = sceAudioOutputBlocking(channel, PSP_AUDIO_VOLUME_MAX, (void *)data);
    if (rc < 0) {
        warning("Playback failed", rc);
        audio_stop();
        return 0;
    }
    return 1;
}

void audio_play(int id)
{
    if (!id || !reserve(SAMPLES, PSP_AUDIO_FORMAT_STEREO))
        return;
    int rc = sqlite3_blob_open(app.store.db, "main", "media", "data", id, 0, &stream);
    if (rc != SQLITE_OK || !sqlite3_blob_bytes(stream) || sqlite3_blob_bytes(stream) % 2) {
        message(LOG_ONLY_WARNING, "[Audio] Invalid PCM clip");
        audio_stop();
        return;
    }
    message(0, "[Audio] Playing card");
    audio_update();
}

void audio_effect(enum Sound sound)
{
    // Navigation must never interrupt speech or its final queued block.
    if (stream || !app.sfx || (unsigned)sound >= SOUND_COUNT || !lengths[sound])
        return;
    // The first card may take longer to draw than one streaming block.
    // Submit the complete resident clip before the main loop starts drawing.
    if (reserve(lengths[sound], PSP_AUDIO_FORMAT_MONO))
        submit(effects[sound], lengths[sound] * sizeof(short));
}

int audio_update(void)
{
    if (channel < 0)
        return 0;
    int length = stream ? sqlite3_blob_bytes(stream) : 0;
    if (!stream || offset) {
        int rest = sceAudioGetChannelRestLen(channel);
        if (rest < 0) {
            warning("Channel status failed", rest);
            audio_stop();
            return 0;
        }
        if (offset >= length) {
            if (!rest)
                audio_stop();
            return channel >= 0;
        }
        if (rest > SAMPLES / 2)
            return 1;
    }

    short *out = pcm[buffer];
    int bytes = length - offset;
    if (bytes > 2 * SAMPLES)
        bytes = 2 * SAMPLES;
    int rc = sqlite3_blob_read(stream, out, bytes, offset);
    if (rc != SQLITE_OK) {
        warning("Read failed", rc);
        audio_stop();
        return 0;
    }
    memset(out + bytes / 2, 0, 2 * SAMPLES - bytes);
    // Expand mono in place, from the end, without another streaming buffer.
    for (int i = SAMPLES - 1; i >= 0; --i) {
        short value = out[i];
        out[2 * i] = out[2 * i + 1] = value;
    }
    if (!submit(out, sizeof(pcm[0])))
        return 0;
    offset += bytes;
    buffer ^= 1;
    return 1;
}
