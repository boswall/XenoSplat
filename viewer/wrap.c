#include "wrap.h"

#include <stdbool.h>
#include <string.h>

#include "glyphs.h"

void wrap(const char *text, uint32_t columns, char *lines, size_t bytes)
{
	size_t at = 0;
	bool first = true;
	while (*text && at + 1 < bytes) {
		// The most of the line that fits, remembering its last space.
		size_t end = 0;
		size_t space = 0;
		uint32_t cells = 0;
		while (text[end] && text[end] != '\n' && cells < columns) {
			if (text[end] == ' ')
				space = end;
			end += glyphs_length(text + end);
			cells++;
		}
		size_t length = end;
		// Broken at the last space, unless that is the line's first character and would leave it empty.
		if (cells == columns && text[end] && text[end] != '\n' && text[end] != ' ' && space > 0)
			length = space;
		if (!first)
			lines[at++] = '\n';
		first = false;
		for (size_t i = 0; i < length && at + 1 < bytes;) {
			const size_t character = glyphs_length(text + i);
			if (at + character + 1 > bytes)
				break;
			memcpy(lines + at, text + i, character);
			at += character;
			i += character;
		}
		text += length;
		if (*text == '\n')
			text++;
		else
			while (*text == ' ')
				text++;
	}
	lines[at] = '\0';
}
