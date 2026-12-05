// Numbers in the converter's big-endian files, read where they lie: the console is big-endian too.
#ifndef SPLAT_BYTES_H
#define SPLAT_BYTES_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

_Static_assert(__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, "the converter's files are big-endian, as the console is");

static inline uint32_t u32_at(const uint8_t *data, size_t offset)
{
	uint32_t value;
	memcpy(&value, data + offset, sizeof value);
	return value;
}

static inline float f32_at(const uint8_t *data, size_t offset)
{
	float value;
	memcpy(&value, data + offset, sizeof value);
	return value;
}

static inline uint32_t u16_at(const uint8_t *data, size_t offset)
{
	return (uint32_t)data[offset] << 8 | data[offset + 1];
}

#endif
