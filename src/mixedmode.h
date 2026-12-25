#ifndef MIXEDMODE_H
#define MIXEDMODE_H

#include <stdint.h>

enum {
    MIXED_MODE_NONE = 0,
    MIXED_MODE_ABSOLUTE = 1,
    MIXED_MODE_THIS = 2,
    MIXED_MODE_POINTER = 3
};

typedef struct MixedModeRef {
    int kind;
    uint32_t address;
    int32_t disp;
} MixedModeRef;

/* Find the exclusive input-mode field read by a 32-bit getKeyCommon body. */
int mixed_find_mode(const unsigned char *code, int len, MixedModeRef *out);

#endif
