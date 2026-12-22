#include "app.h"
#include <pspaudio.h>
#include <pspkernel.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

App app;
static int reserved, rest, warnings, submitted;
static const void *flushed;
static int frames, mono;
static short output[PSP_AUDIO_SAMPLE_ALIGN(44100 / 2)];

void message(int error, const char *text)
{
    assert(strstr(text, "[Audio]"));
    if (error)
        assert(error == LOG_ONLY_WARNING);
    warnings += !!error;
}

int sceAudioChReserve(int channel, int samples, int format)
{
    assert(channel == PSP_AUDIO_NEXT_CHANNEL && !reserved);
    mono = format == PSP_AUDIO_FORMAT_MONO;
    if (mono)
        assert(samples > 0 && !(samples % 64) && samples <= (int)(sizeof(output) / sizeof(short)));
    else
        assert(samples == 2048 && format == PSP_AUDIO_FORMAT_STEREO);
    frames = samples;
    reserved = 1;
    return 0;
}

int sceAudioChRelease(int channel)
{
    assert(channel == 0 && reserved);
    reserved = rest = 0;
    return 0;
}

int sceAudioGetChannelRestLen(int channel)
{
    assert(channel == 0 && reserved);
    return rest;
}

void sceKernelDcacheWritebackRange(const void *data, unsigned size)
{
    assert(size == frames * (mono ? 1 : 2) * sizeof(short));
    flushed = data;
}

int sceAudioOutputBlocking(int channel, int volume, void *data)
{
    assert(channel == 0 && reserved && volume == PSP_AUDIO_VOLUME_MAX);
    assert(data == flushed && !((uintptr_t)data % 64));
    flushed = NULL;
    memcpy(output, data, frames * (mono ? 1 : 2) * sizeof(short));
    rest = frames;
    submitted++;
    return rest;
}

static void check_effects(void)
{
    const char *themes[] = {"Pixel", "Arcade", "Glyphtone", "Chemical"};
    unsigned hashes[sizeof(themes) / sizeof(*themes) * SOUND_COUNT];
    int n = 0;
    for (unsigned set = 0; set < sizeof(themes) / sizeof(*themes); ++set) {
        char path[80];
        snprintf(path, sizeof(path), "build/sfx-theme/%s", themes[set]);
        app.sfx = set + 1;
        audio_load_effects(path, NULL);
        for (int sound = 0; sound < SOUND_COUNT; ++sound) {
            unsigned hash = 2166136261u;
            int before = submitted;
            audio_effect(sound);
            // Simulate a first card that takes longer than one 2048-frame
            // block to draw. The next update must never restart a tail.
            assert(reserved && submitted == before + 1);
            rest = 0;
            assert(!audio_update() && !reserved && submitted == before + 1);
            assert(mono);
            int audible = 0;
            for (int i = 0; i < frames; ++i) {
                audible |= output[i] != 0;
                hash = (hash ^ (unsigned short)output[i]) * 16777619u;
            }
            assert(audible);
            for (int i = 0; i < n; ++i)
                assert(hashes[i] != hash);
            hashes[n++] = hash;
        }
    }
    app.sfx = SFX_OFF;
    int before = submitted;
    audio_effect(MOVE);
    assert(!reserved && submitted == before);
}

static void check_external(const char *folder)
{
    // One good file, one missing, and three bad files. No stale sounds.
    app.sfx = 1;
    audio_load_effects("build/sfx-theme/Pixel", NULL);
    audio_effect(OPEN);
    assert(reserved);
    int before = submitted;
    audio_load_effects(folder, NULL);
    assert(!reserved && warnings == 4);
    for (int i = OPEN; i < SOUND_COUNT; ++i)
        audio_effect(i);
    assert(before == submitted);
    audio_load_effects(folder, "build/sfx-theme/Chemical");
    assert(warnings == 8);
    for (int i = OPEN; i < SOUND_COUNT; ++i) {
        audio_effect(i);
        ++before;
        assert(reserved && before == submitted);
        rest = 0;
        assert(!audio_update() && !reserved);
    }
    char path[320];
    snprintf(path, sizeof(path), "%s/move.wav", folder);
    assert(!remove(path));
    audio_effect(MOVE);
    assert(submitted == before + 1 && frames == 64);
    assert(output[0] == 1234 && output[1] == -3210 && output[2] == 42);
    for (int i = 3; i < frames; ++i)
        assert(!output[i]);
    audio_load_effects(NULL, NULL);
    audio_effect(MOVE);
    assert(!reserved && submitted == before + 1);
    warnings = 0;
}

int main(int argc, char **argv)
{
    sqlite3 *db;
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    app.store.db = db;
    assert(sqlite3_exec(db, "CREATE TABLE media(id INTEGER PRIMARY KEY,data BLOB);"
                        "INSERT INTO media VALUES(1,zeroblob(4098));"
                        "INSERT INTO media VALUES(2,zeroblob(1))", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_blob *blob;
    assert(sqlite3_blob_open(db, "main", "media", "data", 1, 1, &blob) == SQLITE_OK);
    short pcm[2049];
    for (int i = 0; i < 2049; ++i)
        pcm[i] = i - 1024;
    assert(sqlite3_blob_write(blob, pcm, sizeof(pcm), 0) == SQLITE_OK);
    assert(sqlite3_blob_close(blob) == SQLITE_OK);

    audio_play(1);
    for (int i = 0; i < 2048; ++i)
        assert(output[i * 2] == pcm[i] && output[i * 2 + 1] == pcm[i]);
    app.sfx = 2;
    audio_effect(MOVE);
    assert(audio_update() && submitted == 1);
    rest = 0;
    assert(audio_update() && submitted == 2);
    assert(output[0] == pcm[2048] && output[1] == pcm[2048]);
    for (int i = 2; i < 4096; ++i)
        assert(output[i] == 0);
    rest = 1;
    assert(audio_update() && reserved);
    rest = 0;
    assert(!audio_update() && !reserved);

    app.sfx = 1;
    audio_load_effects("build/sfx-theme/Pixel", NULL);
    audio_effect(OPEN);
    int before = submitted;
    rest = 1;
    assert(audio_update() && reserved && submitted == before);
    rest = 0;
    assert(!audio_update() && !reserved && submitted == before);
    check_effects();
    assert(!reserved && !warnings && argc == 2);
    check_external(argv[1]);
    audio_play(2);
    audio_play(99);
    assert(!reserved && warnings == 2);
    audio_play(1);
    assert(reserved && output[0] == pcm[0]);
    audio_play(1);
    audio_stop();
    assert(!reserved && sqlite3_close(db) == SQLITE_OK);
    return 0;
}
