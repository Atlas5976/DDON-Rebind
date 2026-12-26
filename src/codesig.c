#include "codesig.h"

#include <string.h>

#define SIG_MAX 192

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static size_t parse_pattern(const char *pattern, uint8_t *bytes, uint8_t *mask) {
    size_t len = 0;
    while (pattern && *pattern) {
        int hi;
        int lo;
        if (*pattern == ' ') {
            pattern++;
            continue;
        }
        if (len >= SIG_MAX || !pattern[1]) {
            return 0;
        }
        if (pattern[0] == '?' && pattern[1] == '?') {
            bytes[len] = 0;
            mask[len] = 0;
        } else {
            hi = hex_digit(pattern[0]);
            lo = hex_digit(pattern[1]);
            if (hi < 0 || lo < 0) {
                return 0;
            }
            bytes[len] = (uint8_t)(hi << 4 | lo);
            mask[len] = 1;
        }
        len++;
        pattern += 2;
    }
    return mask[0] ? len : 0;
}

long code_find(const uint8_t *data, size_t size, const char *pattern, size_t start) {
    uint8_t bytes[SIG_MAX];
    uint8_t mask[SIG_MAX] = {0};
    size_t len = parse_pattern(pattern, bytes, mask);
    size_t at = start;
    if (!data || len == 0 || size < len) {
        return -1;
    }
    while (at + len <= size) {
        const uint8_t *hit = memchr(data + at, bytes[0], size - len + 1 - at);
        size_t i;
        if (!hit) {
            return -1;
        }
        at = (size_t)(hit - data);
        for (i = 1; i < len; i++) {
            if (mask[i] && data[at + i] != bytes[i]) {
                break;
            }
        }
        if (i == len) {
            return (long)at;
        }
        at++;
    }
    return -1;
}

int code_find_unique(const uint8_t *data, size_t size, const char *pattern, size_t *offset) {
    long first = code_find(data, size, pattern, 0);
    if (first < 0 || code_find(data, size, pattern, (size_t)first + 1) >= 0) {
        return 0;
    }
    if (offset) {
        *offset = (size_t)first;
    }
    return 1;
}
