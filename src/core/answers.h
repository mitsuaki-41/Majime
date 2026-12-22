#ifndef MAJIME_ANSWERS_H
#define MAJIME_ANSWERS_H

#include <sqlite3.h>
#include <stdint.h>

typedef struct {
    sqlite3_file *file;
    char *path;
    sqlite3_int64 size;
    int failed;
} AnswerLog;

typedef struct {
    int64_t review, time;
    int32_t card, revision;
    int rating, retention;
} Answer;

enum { ANSWER_BYTES = 64 };

int answers_open(AnswerLog *log, const char *database);
int answers_prepare(AnswerLog *log);
int answers_append(AnswerLog *log, const char *uuid, const Answer *answer);
int answers_read(AnswerLog *log, const char *uuid, sqlite3_int64 offset, Answer *answer);
int answers_clear(AnswerLog *log);
int answers_close(AnswerLog *log, int committed);

#endif
