#ifndef PADBIND_CAPTURE_H
#define PADBIND_CAPTURE_H

#include "padbind.h"

#include <stdint.h>

#define PAD_CAPTURE_MS 5000

typedef enum PadCaptureStatus {
    PAD_CAPTURE_IDLE = 0,
    PAD_CAPTURE_WAIT_RELEASE,
    PAD_CAPTURE_LISTEN,
    PAD_CAPTURE_DONE,
    PAD_CAPTURE_TIMEOUT
} PadCaptureStatus;

typedef struct PadCapture {
    PadCaptureStatus status;
    uint16_t chord;
    uint16_t held;
    uint32_t listen_started_ms;
    int trigger_threshold;
    int saw_input;
} PadCapture;

void pad_capture_start(PadCapture *capture, int trigger_threshold);
PadCaptureStatus pad_capture_update(PadCapture *capture, const PadState *state, uint32_t now_ms);
uint32_t pad_capture_remaining_ms(const PadCapture *capture, uint32_t now_ms);

#endif
