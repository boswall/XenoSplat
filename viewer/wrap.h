// Breaking text into lines to fit a width of the font's cells.
#ifndef SPLAT_WRAP_H
#define SPLAT_WRAP_H

#include <stddef.h>
#include <stdint.h>

// Breaks text into lines of at most columns cells, at a space where there is one, joined by '\n' into lines, which
// holds bytes. A cell is a byte: the text is ASCII.
void wrap(const char *text, uint32_t columns, char *lines, size_t bytes);

#endif
