#ifndef MAJIME_RECORDING_H
#define MAJIME_RECORDING_H

#include <sqlite3.h>

// One card side at a time. Output is interleaved stereo at 44.1 kHz.
int recording_open(sqlite3 *db, int id);
int recording_read(short *out, int frames); // frames written, 0 at EOF, -1 on error
void recording_close(void);

#endif
