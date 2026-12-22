#ifndef MAJIME_STORAGE_H
#define MAJIME_STORAGE_H

typedef struct {
    unsigned write_us, sync_us, writes, syncs, db_writes;
    // Details of the longest single xWrite during this answer.
    const char *peak_file;
    unsigned long long peak_offset;
    unsigned peak_bytes, peak_us, seek_us, transfer_us;
} StorageStats;

int storage_init(void);
void storage_begin_stats(void);
StorageStats storage_end_stats(void);

#endif
