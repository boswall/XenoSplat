// The characters xsdk's 10x20 font can draw. xsdk draws any other as a box; the Viewer shows it as "?" instead
// (spec, "Viewer screens"), so that a name in a script the font lacks reads plainly.
#ifndef SPLAT_GLYPHS_H
#define SPLAT_GLYPHS_H

#include <stddef.h>
#include <stdint.h>

// Copies length bytes of UTF-8 text into out, which holds bytes, its terminator included: each character the font
// lacks, and each byte that isn't UTF-8, becomes "?"; newlines are kept. Stops at a character that doesn't fit.
void glyphs_fit(const char *text, size_t length, char *out, size_t bytes);

// The bytes of UTF-8 text's first character, at least 1, and the cells it takes: one each.
size_t glyphs_length(const char *text);

#endif
