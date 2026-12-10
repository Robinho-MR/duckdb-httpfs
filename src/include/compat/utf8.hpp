#pragma once

#include "compat/common.hpp"

namespace duckdb {
inline namespace httpfs_stable {

//! The UTF-8 operations the XML parser needs
struct Utf8Proc {
	//! Decodes the codepoint at the start of the text; returns -1 if the encoding is invalid
	static int32_t UTF8ToCodepoint(const char *c, int &sz, idx_t remaining) {
		auto byte = static_cast<uint8_t>(c[0]);
		int length;
		int32_t codepoint;
		if (byte < 0x80) {
			sz = 1;
			return byte;
		} else if ((byte & 0xE0) == 0xC0) {
			length = 2;
			codepoint = byte & 0x1F;
		} else if ((byte & 0xF0) == 0xE0) {
			length = 3;
			codepoint = byte & 0x0F;
		} else if ((byte & 0xF8) == 0xF0) {
			length = 4;
			codepoint = byte & 0x07;
		} else {
			sz = 1;
			return -1;
		}
		if (static_cast<idx_t>(length) > remaining) {
			sz = 1;
			return -1;
		}
		for (int i = 1; i < length; i++) {
			auto next = static_cast<uint8_t>(c[i]);
			if ((next & 0xC0) != 0x80) {
				sz = 1;
				return -1;
			}
			codepoint = (codepoint << 6) | (next & 0x3F);
		}
		sz = length;
		return codepoint;
	}

	//! Whether the text is well-formed UTF-8: no overlong forms, surrogates or codepoints past U+10FFFF
	static bool IsValid(const char *s, idx_t len) {
		idx_t position = 0;
		while (position < len) {
			int size;
			auto codepoint = UTF8ToCodepoint(s + position, size, len - position);
			if (codepoint < 0 || (codepoint >= 0xD800 && codepoint <= 0xDFFF) || codepoint > 0x10FFFF) {
				return false;
			}
			static constexpr int32_t MINIMUM[] = {0, 0, 0x80, 0x800, 0x10000};
			if (codepoint < MINIMUM[size]) {
				return false;
			}
			position += static_cast<idx_t>(size);
		}
		return true;
	}

	static bool CodepointToUtf8(int cp, int &sz, char *c) {
		if (cp < 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
			return false;
		}
		if (cp < 0x80) {
			sz = 1;
			c[0] = static_cast<char>(cp);
		} else if (cp < 0x800) {
			sz = 2;
			c[0] = static_cast<char>(0xC0 | (cp >> 6));
			c[1] = static_cast<char>(0x80 | (cp & 0x3F));
		} else if (cp < 0x10000) {
			sz = 3;
			c[0] = static_cast<char>(0xE0 | (cp >> 12));
			c[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
			c[2] = static_cast<char>(0x80 | (cp & 0x3F));
		} else {
			sz = 4;
			c[0] = static_cast<char>(0xF0 | (cp >> 18));
			c[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
			c[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
			c[3] = static_cast<char>(0x80 | (cp & 0x3F));
		}
		return true;
	}
};

} // namespace httpfs_stable
} // namespace duckdb
