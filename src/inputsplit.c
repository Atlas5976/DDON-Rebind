#include "inputsplit.h"

static int chord_from_snap(const KeyEntrySnap *snap, const KeyMasks *masks, PadChord *chord) {
    int button;
    int matched = 0;
    if (!snap || !masks || !chord || (snap->flag & 1u) == 0 || snap->pad == 0) {
        if (chord) {
            chord->buttons = 0;
        }
        return 0;
    }
    chord->buttons = 0;
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        uint32_t mask = masks->button[button];
        if (!mask || (snap->pad & mask) != mask) {
            continue;
        }
        if (pad_button_is_modifier(button)) {
            uint16_t flag = masks->modifier_flag[button];
            if (flag && (snap->flag & flag) == 0) {
                continue;
            }
        }
        chord->buttons |= pad_button_bit(button);
        matched = 1;
    }
    return matched;
}

int pad_bind_query(const PadBind *bind, int get_type, const PadState *now, const PadState *before,
                   int trigger_threshold) {
    int down_now;
    int down_before;
    if (!bind || !now) {
        return 0;
    }
    down_now = pad_bind_down(bind, now, trigger_threshold);
    down_before = before ? pad_bind_down(bind, before, trigger_threshold) : 0;
    switch (get_type) {
    case PAD_GET_ON:
    case PAD_GET_REP:
        return down_now;
    case PAD_GET_OLD:
        return down_before;
    case PAD_GET_TRG:
        return down_now && !down_before;
    case PAD_GET_REL:
        return !down_now && down_before;
    case PAD_GET_CHG:
        return down_now != down_before;
    default:
        return down_now;
    }
}

int key_snap_query(const KeyEntrySnap *snap, const KeyMasks *masks, int get_type, const PadState *now,
                   const PadState *before, int trigger_threshold) {
    PadBind bind;
    if (!chord_from_snap(snap, masks, &bind.chord[0])) {
        return 0;
    }
    bind.chord[1].buttons = 0;
    if (snap->pad2 && (snap->flag & 0x0100u)) {
        KeyEntrySnap second = *snap;
        second.pad = snap->pad2;
        second.flag = (uint16_t)(snap->flag >> 8);
        chord_from_snap(&second, masks, &bind.chord[1]);
    }
    return pad_bind_query(&bind, get_type, now, before, trigger_threshold);
}
