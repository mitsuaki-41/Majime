#include "recording.h"
#include <stdlib.h>
#include <string.h>

#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_NO_STDIO
#define MINIMP3_IMPLEMENTATION
#include "minimp3_ex.h"

enum { OUTPUT_HZ = 44100 };
enum Kind { INVALID, PCM, MP3, LIST };

typedef struct { short left, right; } Sample;

static sqlite3 *db;
static sqlite3_blob *list, *clip;
static int position, offset;
static enum Kind kind;
static mp3dec_ex_t decoder;
static unsigned char *compressed;
static short *samples;
static int available, phase, last, ended;
static Sample current, next;

static enum Kind media_kind(int id)
{
    sqlite3_stmt *q = NULL;
    enum Kind result = INVALID;
    if (sqlite3_prepare_v2(db, "SELECT kind FROM media WHERE id=?", -1, &q, NULL) == SQLITE_OK) {
        sqlite3_bind_int(q, 1, id);
        if (sqlite3_step(q) == SQLITE_ROW) {
            const char *name = (const char *)sqlite3_column_text(q, 0);
            if (name && !strcmp(name, "pcm")) result = PCM;
            if (name && !strcmp(name, "mp3")) result = MP3;
            if (name && !strcmp(name, "audio_list")) result = LIST;
        }
    }
    sqlite3_finalize(q);
    return result;
}

static void close_clip(void)
{
    if (kind == MP3)
        mp3dec_ex_close(&decoder);
    free(compressed);
    compressed = NULL;
    if (clip)
        sqlite3_blob_close(clip);
    clip = NULL;
    kind = INVALID;
}

void recording_close(void)
{
    close_clip();
    if (list)
        sqlite3_blob_close(list);
    list = NULL;
    position = 0;
    db = NULL;
}

static int seek_mp3(uint64_t pos, void *unused)
{
    (void)unused;
    if (pos > (uint64_t)sqlite3_blob_bytes(clip))
        return -1;
    offset = (int)pos;
    return 0;
}

static size_t read_mp3(void *buf, size_t size, void *unused)
{
    (void)unused;
    size_t left = sqlite3_blob_bytes(clip) - offset;
    if (size > left)
        size = left;
    if (size && sqlite3_blob_read(clip, buf, (int)size, offset) != SQLITE_OK)
        return (size_t)-1;
    offset += (int)size;
    return size;
}

static int sample(Sample *out)
{
    if (!available) {
        mp3dec_frame_info_t info;
        available = (int)mp3dec_ex_read_frame(&decoder, &samples, &info, MINIMP3_MAX_SAMPLES_PER_FRAME);
        if (!available)
            return 0;
    }
    out->left = *samples++;
    out->right = decoder.info.channels == 2 ? *samples++ : out->left;
    available -= decoder.info.channels;
    return 1;
}

static int open_mp3(int bytes)
{
    // Read short recordings just once. Longer files use bounded callback I/O.
    static mp3dec_io_t io = {read_mp3, NULL, seek_mp3, NULL};
    if (bytes <= MINIMP3_IO_SIZE) {
        compressed = malloc(bytes);
        if (!compressed || sqlite3_blob_read(clip, compressed, bytes, 0) != SQLITE_OK ||
            mp3dec_ex_open_buf(&decoder, compressed, bytes, MP3D_DO_NOT_SCAN))
            return 0;
    } else if (mp3dec_ex_open_cb(&decoder, &io, MP3D_DO_NOT_SCAN)) {
        return 0;
    }
    available = phase = ended = 0;
    if (decoder.info.layer != 3 || decoder.info.hz <= 0 ||
        (decoder.info.channels != 1 && decoder.info.channels != 2) || !sample(&current))
        return 0;
    last = !sample(&next);
    if (last)
        next = current;
    return 1;
}

static int open_clip(int id, enum Kind type)
{
    kind = type;
    if ((kind != PCM && kind != MP3) ||
        sqlite3_blob_open(db, "main", "media", "data", id, 0, &clip) != SQLITE_OK)
        return 0;
    offset = 0;
    int bytes = sqlite3_blob_bytes(clip);
    return bytes > 0 && (kind == PCM ? !(bytes & 1) : open_mp3(bytes));
}

static int next_clip(void)
{
    unsigned char b[4];
    if (sqlite3_blob_read(list, b, sizeof(b), position) != SQLITE_OK || (b[3] & 128))
        return 0;
    position += 4;
    int id = b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24;
    return id > 0 && open_clip(id, media_kind(id));
}

int recording_open(sqlite3 *source, int id)
{
    recording_close();
    db = source;
    enum Kind type = media_kind(id);
    if (type == LIST) {
        if (sqlite3_blob_open(db, "main", "media", "data", id, 0, &list) == SQLITE_OK &&
            sqlite3_blob_bytes(list) % 4 == 0 && next_clip())
            return 1;
    } else if (open_clip(id, type)) {
        return 1;
    }
    recording_close();
    return 0;
}

static short interpolate(int a, int b)
{
    return (short)((a * (OUTPUT_HZ - phase) + b * phase) / OUTPUT_HZ);
}

static int decode(short *out, int frames)
{
    // Carry the fractional sample position across MP3 frames and PSP blocks.
    int n = 0;
    while (n < frames && !ended) {
        *out++ = interpolate(current.left, next.left);
        *out++ = interpolate(current.right, next.right);
        ++n;
        phase += decoder.info.hz;
        while (phase >= OUTPUT_HZ) {
            phase -= OUTPUT_HZ;
            if (last) {
                ended = 1;
                break;
            }
            current = next;
            last = !sample(&next);
        }
    }
    return decoder.last_error ? -1 : n;
}

static int read_pcm(short *out, int frames)
{
    int left = (sqlite3_blob_bytes(clip) - offset) / 2;
    int n = frames < left ? frames : left;
    if (n && sqlite3_blob_read(clip, out, n * 2, offset) != SQLITE_OK)
        return -1;
    offset += n * 2;
    for (int i = n - 1; i >= 0; --i) {
        short value = out[i];
        out[2 * i] = out[2 * i + 1] = value;
    }
    return n;
}

int recording_read(short *out, int frames)
{
    int written = 0;
    while (clip && written < frames) {
        int n = kind == PCM ? read_pcm(out, frames - written) : decode(out, frames - written);
        if (n < 0)
            return -1;
        written += n;
        out += 2 * n;
        if (written == frames)
            break;
        close_clip();
        if (!list || position == sqlite3_blob_bytes(list))
            break;
        if (!next_clip())
            return -1;
    }
    return written;
}
