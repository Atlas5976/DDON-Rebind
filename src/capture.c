#include "capture.h"

#include <string.h>

void pad_capture_start(PadCapture *capture, int trigger_threshold) {
    if (!capture) {
        return;
    }
    memset(capture, 0, sizeof(*capture));
    capture->status = PAD_CAPTURE_WAIT_RELEASE;
    capture->trigger_threshold = trigger_threshold > 0 ? trigger_threshold : 30;
}

PadCaptureStatus pad_capture_update(PadCapture *capture, const PadState *state, uint32_t now_ms) {
    uint16_t held;
    if (!capture || capture->status == PAD_CAPTURE_IDLE || capture->status == PAD_CAPTURE_DONE ||
        capture->status == PAD_CAPTURE_TIMEOUT) {
        return capture ? capture->status : PAD_CAPTURE_IDLE;
    }

    held = pad_state_bits(state, capture->trigger_threshold);
    capture->held = held;

    if (capture->status == PAD_CAPTURE_WAIT_RELEASE) {
        if (held == 0) {
            capture->status = PAD_CAPTURE_LISTEN;
            capture->listen_started_ms = now_ms;
        }
        return capture->status;
    }

    if (held != 0) {
        uint16_t rest = (uint16_t)(held & (held - 1));
        capture->saw_input = 1;
        if (rest != 0) {
            capture->chord = held;
            capture->status = PAD_CAPTURE_DONE;
            return capture->status;
        }
        /* Buttons are released one at a time, so a smaller hold never replaces the recorded button. */
        if ((capture->chord & held) == 0) {
            capture->chord = held;
        }
    } else if (capture->saw_input) {
        capture->status = PAD_CAPTURE_DONE;
        return capture->status;
    }

    if (now_ms - capture->listen_started_ms >= PAD_CAPTURE_MS) {
        capture->status = capture->saw_input ? PAD_CAPTURE_DONE : PAD_CAPTURE_TIMEOUT;
    }
    return capture->status;
}

uint32_t pad_capture_remaining_ms(const PadCapture *capture, uint32_t now_ms) {
    uint32_t elapsed;
    if (!capture) {
        return 0;
    }
    if (capture->status == PAD_CAPTURE_WAIT_RELEASE) {
        return PAD_CAPTURE_MS;
    }
    if (capture->status != PAD_CAPTURE_LISTEN) {
        return 0;
    }
    elapsed = now_ms - capture->listen_started_ms;
    if (elapsed >= PAD_CAPTURE_MS) {
        return 0;
    }
    return PAD_CAPTURE_MS - elapsed;
}
