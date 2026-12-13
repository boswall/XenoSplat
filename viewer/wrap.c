#include "wrap.h"

#include <string.h>

void wrap(const char *text, uint32_t columns, char *lines, size_t bytes)
{
	size_t at = 0;
	while (*text && at + 1 < bytes) {
		size_t length = strlen(text);
		if (length > columns) {
			length = columns;
			while (length > 0 && text[length] != ' ')
				length--;
			if (length == 0)
				length = columns;
		}
		if (at && at + 1 < bytes)
			lines[at++] = '\n';
		for (size_t i = 0; i < length && at + 1 < bytes; i++)
			lines[at++] = text[i];
		text += length;
		while (*text == ' ')
			text++;
	}
	lines[at] = '\0';
}
