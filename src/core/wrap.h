#ifndef MAJIME_WRAP_H
#define MAJIME_WRAP_H

enum { LINE_BYTES = 250 };

// The returned offset includes any trailing spaces and one explicit newline.
const char *wrap_line(const char *start, float limit, float (*measure)(const char *glyph));

#endif
