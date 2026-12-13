// Breaking text into lines to fit a width of the font's cells.
#ifndef SPLAT_WRAP_H
#define SPLAT_WRAP_H

#include <stddef.h>
#include <stdint.h>

// Breaks UTF-8 text into lines of at most columns cells, a character a cell, at a space where there is one, joined by
// '\n' into lines, which holds bytes. A newline in text ends a line there too. Never splits a character.
void wrap(const char *text, uint32_t columns, char *lines, size_t bytes);

#endif
