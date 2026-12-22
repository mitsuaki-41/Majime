#include "answers.h"
#include "fsrs.h"
#include <stdlib.h>
#include <string.h>

// Use the same VFS as SQLite, including the PSP's device sync and I/O timings.
// The path and native handle must survive moving the Store to the close worker.
static int open_file(AnswerLog *log, int create)
{
    sqlite3_vfs *vfs = sqlite3_vfs_find(NULL);
    sqlite3_file *file = calloc(1, vfs->szOsFile);
    if (!file)
        return 0;
    int flags = SQLITE_OPEN_MAIN_JOURNAL | SQLITE_OPEN_READWRITE;
    if (create)
        flags |= SQLITE_OPEN_CREATE;
    if (vfs->xOpen(vfs, log->path, file, flags, NULL) != SQLITE_OK) {
        free(file);
        return 0;
    }
    log->file = file;
    if (file->pMethods->xFileSize(file, &log->size) != SQLITE_OK)
        return 0;
    // Never overwrite a previously synced session.
    return !create || log->size == 0;
}

int answers_open(AnswerLog *log, const char *database)
{
    sqlite3_vfs *vfs = sqlite3_vfs_find(NULL);
    int limit = vfs->mxPathname + 1;
    log->path = calloc(1, limit + sizeof("-answers"));
    if (!log->path || vfs->xFullPathname(vfs, database, limit, log->path) != SQLITE_OK)
        return 0;
    strcat(log->path, "-answers");
    int exists;
    if (vfs->xAccess(vfs, log->path, SQLITE_ACCESS_EXISTS, &exists) != SQLITE_OK)
        return 0;
    return !exists || open_file(log, 0);
}

int answers_prepare(AnswerLog *log)
{
    if (log->file || !open_file(log, 1))
        return 0;
    // Force the initial allocation before showing the card. Keep the logical
    // size at zero: the first record overwrites this incomplete prefix, which
    // recovery (including v0.1.18) already ignores after a power loss.
    sqlite3_file *file = log->file;
    return file->pMethods->xWrite(file, "M", 1, 0) == SQLITE_OK &&
           file->pMethods->xSync(file, SQLITE_SYNC_FULL) == SQLITE_OK;
}

static int close_file(AnswerLog *log)
{
    int ok = log->file->pMethods->xClose(log->file) == SQLITE_OK;
    free(log->file);
    log->file = NULL;
    return ok;
}

int answers_clear(AnswerLog *log)
{
    sqlite3_vfs *vfs = sqlite3_vfs_find(NULL);
    return close_file(log) && vfs->xDelete(vfs, log->path, 1) == SQLITE_OK;
}

int answers_close(AnswerLog *log, int committed)
{
    int ok = !log->file || (committed ? answers_clear(log) : close_file(log));
    free(log->path);
    *log = (AnswerLog){0};
    return ok;
}

// Format 1 records store the inputs to the FSRS-6 scheduler. Integers are
// little endian, independent of C struct padding and host word size.
static void put(unsigned char *p, uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        p[i] = (unsigned char)(value >> (8 * i));
}

static uint64_t get(const unsigned char *p, int bytes)
{
    uint64_t value = 0;
    while (bytes)
        value = (value << 8) | p[--bytes];
    return value;
}

static uint32_t checksum(const unsigned char *record)
{
    uint32_t crc = UINT32_MAX;
    for (int i = 0; i < ANSWER_BYTES - 4; ++i) {
        crc ^= record[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    return ~crc;
}

int answers_append(AnswerLog *log, const char *uuid, const Answer *answer)
{
    if (!log->file)
        return 0;
    unsigned char record[ANSWER_BYTES] = {'M', 1, answer->rating, answer->retention};
    memcpy(record + 4, uuid, 32);
    put(record + 36, answer->review, 8);
    put(record + 44, answer->time, 8);
    put(record + 52, answer->card, 4);
    put(record + 56, answer->revision, 4);
    put(record + 60, checksum(record), 4);
    sqlite3_file *file = log->file;
    if (file->pMethods->xWrite(file, record, ANSWER_BYTES, log->size) != SQLITE_OK ||
        file->pMethods->xSync(file, SQLITE_SYNC_FULL) != SQLITE_OK)
        return 0;
    log->size += ANSWER_BYTES;
    return 1;
}

int answers_read(AnswerLog *log, const char *uuid, sqlite3_int64 offset, Answer *answer)
{
    unsigned char record[ANSWER_BYTES];
    sqlite3_file *file = log->file;
    if (file->pMethods->xRead(file, record, ANSWER_BYTES, offset) != SQLITE_OK ||
        record[0] != 'M' || record[1] != 1 || memcmp(record + 4, uuid, 32) ||
        get(record + 60, 4) != checksum(record))
        return 0;
    *answer = (Answer){
        .rating = record[2], .retention = record[3],
        .review = get(record + 36, 8), .time = get(record + 44, 8),
        .card = get(record + 52, 4), .revision = get(record + 56, 4)
    };
    return answer->review > 0 && answer->card > 0 && answer->revision >= 0 &&
           answer->rating >= AGAIN && answer->rating <= EASY &&
           answer->retention >= MIN_RETENTION && answer->retention <= MAX_RETENTION;
}
