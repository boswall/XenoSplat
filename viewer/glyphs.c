#include "glyphs.h"

#include <stdbool.h>

// The font's code points, as ranges: xsdk src/text_font.h at 9e6de98 (X11's misc-fixed 10x20), less glyph 0, its box.
static const uint32_t ranges[][2] = {
	{ 0x0020, 0x007E },
	{ 0x00A0, 0x017F },
	{ 0x0370, 0x0377 },
	{ 0x037A, 0x037E },
	{ 0x0384, 0x038A },
	{ 0x038C, 0x038C },
	{ 0x038E, 0x03A1 },
	{ 0x03A3, 0x04FF },
	{ 0x2000, 0x200A },
	{ 0x2010, 0x2027 },
	{ 0x202F, 0x2064 },
	{ 0x20A0, 0x20B5 },
	{ 0x2190, 0x21FF },
	{ 0x2500, 0x25FF },
};

static bool in_font(uint32_t point)
{
	for (size_t r = 0; r < sizeof ranges / sizeof ranges[0]; r++)
		if (point >= ranges[r][0] && point <= ranges[r][1])
			return true;
	return false;
}

// The code point of the UTF-8 character at text, of at most length bytes, and its bytes; false for bytes that aren't
// one (RFC 3629: no overlong forms, no surrogates, nothing past U+10FFFF).
static bool decode(const uint8_t *text, size_t length, uint32_t *point, size_t *bytes)
{
	const uint8_t lead = text[0];
	uint32_t least;
	if (lead < 0x80) {
		*point = lead;
		*bytes = 1;
		return true;
	}
	if ((lead & 0xE0) == 0xC0) {
		*bytes = 2;
		*point = lead & 0x1F;
		least = 0x80;
	} else if ((lead & 0xF0) == 0xE0) {
		*bytes = 3;
		*point = lead & 0x0F;
		least = 0x800;
	} else if ((lead & 0xF8) == 0xF0) {
		*bytes = 4;
		*point = lead & 0x07;
		least = 0x10000;
	} else {
		return false;
	}
	if (*bytes > length)
		return false;
	for (size_t k = 1; k < *bytes; k++) {
		if ((text[k] & 0xC0) != 0x80)
			return false;
		*point = *point << 6 | (text[k] & 0x3F);
	}
	return *point >= least && *point <= 0x10FFFF && (*point < 0xD800 || *point > 0xDFFF);
}

void glyphs_fit(const char *text, size_t length, char *out, size_t bytes)
{
	const uint8_t *const in = (const uint8_t *)text;
	size_t at = 0;
	for (size_t i = 0; i < length && in[i];) {
		uint32_t point = 0;
		size_t taken = 1;
		const bool character = decode(in + i, length - i, &point, &taken);
		bool drawn = character && (point == '\n' || in_font(point));
#ifdef VIEWER_BREAK_GLYPHS
		// Broken on purpose: every character kept, so that xsdk draws its box for one the font lacks.
		drawn = character;
#endif
		const size_t width = drawn ? taken : 1;
		if (at + width >= bytes)
			break;
		for (size_t k = 0; k < width; k++)
			out[at++] = drawn ? text[i + k] : '?';
		i += character ? taken : 1;
	}
	if (bytes)
		out[at] = '\0';
}

size_t glyphs_length(const char *text)
{
	size_t bytes = 1;
	while ((text[bytes] & 0xC0) == 0x80)
		bytes++;
	return bytes;
}
