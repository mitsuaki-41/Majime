#include "storage.h"
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <sqlite3.h>
#include <string.h>

static sqlite3_vfs *base;
static sqlite3_vfs storage;
// The underlying VFS may use different methods for journals and databases.
// Reserve one wrapper after each native file, aligned for the method table.
typedef struct {
    sqlite3_io_methods methods;
    const sqlite3_io_methods *original;
    int answer_log;
    int flags;
} FileMethods;
static int native_size;

static const sqlite3_io_methods *original(sqlite3_file *file)
{
    return ((const FileMethods *)file->pMethods)->original;
}

static StorageStats stats;
static int measuring;
static unsigned seek_us, transfer_us;

#ifdef __PSP__
// Only time calls made by the active SQLite write. Reads, diagnostics,
// and the background close worker are outside the measurement window.
static int timing_write;
SceOff __real_sceIoLseek(SceUID fd, SceOff offset, int whence);
int __real_sceIoWrite(SceUID fd, const void *data, SceSize size);

SceOff __wrap_sceIoLseek(SceUID fd, SceOff offset, int whence)
{
    if (!timing_write)
        return __real_sceIoLseek(fd, offset, whence);
    unsigned start = sceKernelGetSystemTimeLow();
    SceOff result = __real_sceIoLseek(fd, offset, whence);
    seek_us += sceKernelGetSystemTimeLow() - start;
    return result;
}

int __wrap_sceIoWrite(SceUID fd, const void *data, SceSize size)
{
    if (!timing_write)
        return __real_sceIoWrite(fd, data, size);
    unsigned start = sceKernelGetSystemTimeLow();
    int result = __real_sceIoWrite(fd, data, size);
    transfer_us += sceKernelGetSystemTimeLow() - start;
    return result;
}
#endif

// SQLite issues separate writes for each WAL frame header and page. Merge
// contiguous bytes up to the next SQLite barrier, never across commits.
// The PSP runs one connection at a time. Other handles always write through.
static struct {
    sqlite3_file *file;
    sqlite3_int64 offset;
    int used;
    unsigned char data[64 * 1024] __attribute__((aligned(64)));
} wal;

void storage_begin_stats(void)
{
    stats = (StorageStats){0};
    measuring = 1;
}

StorageStats storage_end_stats(void)
{
    measuring = 0;
    return stats;
}

static int write_device(sqlite3_file *file, const void *src, int size, sqlite3_int64 offset)
{
    if (!measuring)
        return original(file)->xWrite(file, src, size, offset);
    int flags = ((const FileMethods *)file->pMethods)->flags;
    seek_us = transfer_us = 0;
#ifdef __PSP__
    timing_write = 1;
#endif
    unsigned start = sceKernelGetSystemTimeLow();
    int rc = original(file)->xWrite(file, src, size, offset);
    unsigned elapsed = sceKernelGetSystemTimeLow() - start;
#ifdef __PSP__
    timing_write = 0;
#endif
    stats.write_us += elapsed;
    ++stats.writes;
    if (flags & SQLITE_OPEN_MAIN_DB)
        ++stats.db_writes;
    if (stats.writes == 1 || elapsed > stats.peak_us) {
        stats.peak_file = ((const FileMethods *)file->pMethods)->answer_log ? "Answer" :
                          flags & SQLITE_OPEN_WAL ? "WAL" :
                          flags & SQLITE_OPEN_MAIN_DB ? "DB" :
                          flags & SQLITE_OPEN_MAIN_JOURNAL ? "Journal" : "Other";
        stats.peak_offset = offset;
        stats.peak_bytes = size;
        stats.peak_us = elapsed;
        stats.seek_us = seek_us;
        stats.transfer_us = transfer_us;
    }
    return rc;
}

static int flush_wal(sqlite3_file *file)
{
    if (file != wal.file || !wal.used)
        return SQLITE_OK;
    int size = wal.used;
    // Propagate the first I/O error to SQLite. Never replay failed bytes.
    wal.used = 0;
    return write_device(file, wal.data, size, wal.offset);
}

static int write_wal(sqlite3_file *file, const void *src, int size, sqlite3_int64 offset)
{
    if (offset != wal.offset + wal.used || size > (int)sizeof(wal.data) - wal.used) {
        int rc = flush_wal(file);
        if (rc != SQLITE_OK)
            return rc;
    }
    if (size > (int)sizeof(wal.data))
        return write_device(file, src, size, offset);
    if (!wal.used)
        wal.offset = offset;
    memcpy(wal.data + wal.used, src, size);
    wal.used += size;
    return SQLITE_OK;
}

static int read_wal(sqlite3_file *file, void *dst, int size, sqlite3_int64 offset)
{
    int rc = flush_wal(file);
    return rc == SQLITE_OK ? original(file)->xRead(file, dst, size, offset) : rc;
}

static int size_wal(sqlite3_file *file, sqlite3_int64 *size)
{
    int rc = flush_wal(file);
    return rc == SQLITE_OK ? original(file)->xFileSize(file, size) : rc;
}

static int truncate_file(sqlite3_file *file, sqlite3_int64 size)
{
    int rc = flush_wal(file);
    if (rc != SQLITE_OK)
        return rc;
    // SQLite 3.7.4 requests the current DB length after a checkpoint.
    // PSPDEV truncate() copies that many bytes onto the stack and rewrites
    // the file. Never do that for a multi-megabyte deck.
    sqlite3_int64 current;
    rc = original(file)->xFileSize(file, &current);
    if (rc != SQLITE_OK || current == size)
        return rc;
    if (current < 0 || size != 0)
        return SQLITE_IOERR_TRUNCATE;
    return original(file)->xTruncate(file, 0);
}

static int close_wal(sqlite3_file *file)
{
    int rc = flush_wal(file);
    wal.file = NULL;
    int closed = original(file)->xClose(file);
    return rc == SQLITE_OK ? closed : rc;
}

// The PSPDEV 3.7.4 xSync reopens the handle without its original access flags.
static int sync_device(sqlite3_file *file, int flags)
{
    (void)flags;
    int rc = flush_wal(file);
    if (rc != SQLITE_OK)
        return rc;
    unsigned start = measuring ? sceKernelGetSystemTimeLow() : 0;
    int result = sceIoSync("ms0:", 0);
    if (measuring) {
        stats.sync_us += sceKernelGetSystemTimeLow() - start;
        ++stats.syncs;
    }
    return result < 0 ? SQLITE_IOERR_FSYNC : SQLITE_OK;
}

static int open_file(sqlite3_vfs *vfs, const char *path, sqlite3_file *file,
                     int flags, int *actual)
{
    (void)vfs;
    int rc = base->xOpen(base, path, file, flags, actual);
    if (rc != SQLITE_OK)
        return rc;
    FileMethods *wrapper = (FileMethods *)((char *)file + native_size);
    wrapper->original = file->pMethods;
    wrapper->flags = flags;
    size_t len = path ? strlen(path) : 0;
    wrapper->answer_log = len >= 8 && !strcmp(path + len - 8, "-answers");
    sqlite3_io_methods *io = &wrapper->methods;
    *io = *file->pMethods;
    // Limit the advertised interface if compiling against an older SDK.
    if (io->iVersion > 2)
        io->iVersion = 2;
    io->xSync = sync_device;
    io->xWrite = write_device;
    io->xTruncate = truncate_file;
    if ((flags & SQLITE_OPEN_WAL) && !wal.file) {
        wal.file = file;
        io->xWrite = write_wal;
        io->xRead = read_wal;
        io->xFileSize = size_wal;
        io->xClose = close_wal;
    }
    file->pMethods = io;
    return SQLITE_OK;
}

int storage_init(void)
{
    base = sqlite3_vfs_find(NULL);
    if (!base)
        return 0;
    storage = *base;
    native_size = (base->szOsFile + 7) & ~7;
    storage.szOsFile = native_size + sizeof(FileMethods);
    storage.zName = "majime-ms";
    storage.pNext = NULL;
    storage.xOpen = open_file;
    return sqlite3_vfs_register(&storage, 1) == SQLITE_OK;
}
