#include "keytable.h"

#include <string.h>

static const KeyLayout k_layouts[] = {
    {5, 12, 16, 20, 44},
    {5, 12, 14, 18, 44},
    {9, 16, 20, 24, 48}
};

/* Modifier flag bits checked by the game, paired with the pad mask that check uses. */
static const struct {
    uint16_t flag;
    uint32_t mask;
} k_modifier_checks[] = {
    {0x0002, 0x0100},
    {0x0004, 0x0200},
    {0x0008, 0x0400},
    {0x0010, 0x0800},
    {0x0020, 0x0002},
    {0x0040, 0x0004}
};

static const struct {
    int kb;
    int button;
} k_learn[] = {
    {0x01, BTN_A},
    {0x3B, BTN_A},
    {0x3C, BTN_B},
    {0x02, BTN_B},
    {0x3E, BTN_X},
    {0x3F, BTN_Y},
    {0x40, BTN_LB},
    {0x41, BTN_RB},
    {0x42, BTN_LT},
    {0x43, BTN_RT},
    {0x51, BTN_LS},
    {0x52, BTN_RS},
    {0x3D, BTN_START},
    {0x50, BTN_BACK},
    {0x39, BTN_BACK},
    {0x22, BTN_DPAD_UP},
    {0x23, BTN_DPAD_DOWN},
    {0x24, BTN_DPAD_LEFT},
    {0x25, BTN_DPAD_RIGHT},
    {0x0C, BTN_X},
    {0x0D, BTN_Y}
};

const KeyLayout *key_layout_candidates(int *count) {
    if (count) {
        *count = (int)(sizeof(k_layouts) / sizeof(k_layouts[0]));
    }
    return k_layouts;
}

static int read_u32(const KeyMem *mem, uintptr_t addr, uint32_t *value) {
    return mem->read(mem->ctx, addr, value, sizeof(*value));
}

static int read_u16(const KeyMem *mem, uintptr_t addr, uint16_t *value) {
    return mem->read(mem->ctx, addr, value, sizeof(*value));
}

static int read_u8(const KeyMem *mem, uintptr_t addr, uint8_t *value) {
    return mem->read(mem->ctx, addr, value, sizeof(*value));
}

static int mask_plausible(uint32_t mask) {
    return (mask & 0xFF000000u) == 0;
}

static int single_bit(uint32_t mask) {
    return mask != 0 && (mask & (mask - 1u)) == 0;
}

int key_read_entry(const KeyMem *mem, uintptr_t object, const KeyLayout *layout, KeyEntrySnap *snap) {
    if (!read_u16(mem, object + (uintptr_t)layout->flag_off, &snap->flag) ||
        !read_u32(mem, object + (uintptr_t)layout->pad_off, &snap->pad) ||
        !read_u32(mem, object + (uintptr_t)layout->pad2_off, &snap->pad2)) {
        return 0;
    }
    return 1;
}

int key_table_index_matches(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout) {
    int index;
    int exact = 0;
    for (index = 0; index < KEY_TABLE_BASE_LEN; index++) {
        uint32_t object = 0;
        uint8_t kbc = 0;
        if (!read_u32(mem, pointers + (uintptr_t)index * 4u, &object) || object == 0) {
            return -1;
        }
        if (!read_u8(mem, (uintptr_t)object + (uintptr_t)layout->kbc_off, &kbc)) {
            return -1;
        }
        if (kbc == (uint8_t)index) {
            exact++;
        } else if (kbc != 0) {
            return -1;
        }
        /* Missing preset rows are built with mKbcIndex left at 0. The PC
         * common preset has 128 rows for 130 slots, so unused actions such as
         * 0x13 and 0x15 keep that fallback index. */
    }
    return exact;
}

int key_table_valid(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout) {
    int index;
    int nonzero = 0;
    int exact = key_table_index_matches(mem, pointers, layout);
    if (exact < 100) {
        return 0;
    }
    for (index = 0; index < KEY_TABLE_BASE_LEN; index++) {
        uint32_t object = 0;
        KeyEntrySnap snap;
        if (!read_u32(mem, pointers + (uintptr_t)index * 4u, &object) || object == 0) {
            return 0;
        }
        if (!key_read_entry(mem, object, layout, &snap)) {
            return 0;
        }
        if (!mask_plausible(snap.pad) || !mask_plausible(snap.pad2)) {
            return 0;
        }
        if (snap.pad != 0) {
            nonzero++;
        }
    }
    return nonzero >= 8;
}

int key_table_entry(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout, int kb, uint32_t *object) {
    uint8_t kbc = 0;
    KeyEntrySnap snap;
    *object = 0;
    if (kb < 0 || kb >= KEY_TABLE_LEN || !read_u32(mem, pointers + (uintptr_t)kb * 4u, object) || *object == 0) {
        *object = 0;
        return 0;
    }
    if (kb < KEY_TABLE_BASE_LEN) {
        return 1;
    }
    if ((*object & 3u) ||
        !read_u8(mem, (uintptr_t)*object + (uintptr_t)layout->kbc_off, &kbc) ||
        (kbc != (uint8_t)kb && kbc != 0) || !key_read_entry(mem, *object, layout, &snap) ||
        !mask_plausible(snap.pad) || !mask_plausible(snap.pad2)) {
        *object = 0;
        return 0;
    }
    return 1;
}

int key_entry_mirrors_primary(int action, int which, const KeyEntrySnap *original) {
    int kb = pad_action_kb_at(action, which);
    int primary = pad_action_kb_at(action, 0);
    if (!original || which <= 0 || kb < KEY_TABLE_BASE_LEN || kb >= KEY_TABLE_LEN || primary < 0 ||
        primary >= KEY_TABLE_LEN) {
        return 0;
    }
    return original[kb].pad == 0 && original[kb].pad2 == 0 && (original[primary].pad != 0 || original[primary].pad2 != 0);
}

/* cpInputPad reads CATAPULT_CANCEL into the bit after Linking Throw's, where
 * the keyboard input reads Linking Throw twice. */
static const struct {
    uint8_t kb;
    uint8_t primary;
} k_follow_ups[] = {
    {0x1A, 0x19},
};

int key_follow_up_count(void) {
    return (int)(sizeof(k_follow_ups) / sizeof(k_follow_ups[0]));
}

int key_follow_up_at(int i) {
    return i >= 0 && i < key_follow_up_count() ? k_follow_ups[i].kb : -1;
}

int key_follow_up_primary(int kb, const KeyEntrySnap *original) {
    int i;
    if (!original) {
        return -1;
    }
    for (i = 0; i < key_follow_up_count(); i++) {
        const KeyEntrySnap *own = &original[k_follow_ups[i].kb];
        const KeyEntrySnap *primary = &original[k_follow_ups[i].primary];
        if (k_follow_ups[i].kb != kb) {
            continue;
        }
        if ((primary->pad || primary->pad2) && own->pad == primary->pad && own->pad2 == primary->pad2 &&
            (own->flag & 0x7F7Fu) == (primary->flag & 0x7F7Fu)) {
            return k_follow_ups[i].primary;
        }
        return -1;
    }
    return -1;
}

static void assign_mask(KeyMasks *masks, int button, uint32_t mask) {
    if (button < 0 || button >= PAD_BTN_COUNT || !single_bit(mask)) {
        return;
    }
    if (masks->button[button] == 0) {
        masks->button[button] = mask;
    }
}

/* The client's pad word keeps Back, the stick clicks, Start and the D-pad in
 * its low byte. Back and Start are learned only from Chat and the game menu,
 * so moving those actions off their buttons would otherwise leave the
 * buttons unusable for any other binding. */
static const struct {
    int button;
    uint32_t mask;
} k_fallback_masks[] = {
    {BTN_BACK, 0x0001},
    {BTN_LS, 0x0002},
    {BTN_RS, 0x0004},
    {BTN_START, 0x0008},
    {BTN_DPAD_UP, 0x0010},
    {BTN_DPAD_RIGHT, 0x0020},
    {BTN_DPAD_DOWN, 0x0040},
    {BTN_DPAD_LEFT, 0x0080}
};

static void learn_fallback_masks(KeyMasks *masks) {
    int i;
    for (i = 0; i < (int)(sizeof(k_fallback_masks) / sizeof(k_fallback_masks[0])); i++) {
        int button;
        int taken = 0;
        if (masks->button[k_fallback_masks[i].button] != 0) {
            continue;
        }
        for (button = 0; button < PAD_BTN_COUNT; button++) {
            if (masks->button[button] & k_fallback_masks[i].mask) {
                taken = 1;
                break;
            }
        }
        if (!taken) {
            masks->button[k_fallback_masks[i].button] = k_fallback_masks[i].mask;
        }
    }
}

static void learn_modifier_flags(KeyMasks *masks) {
    int button;
    int i;
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        masks->modifier_flag[button] = 0;
        if (!pad_button_is_modifier(button) || masks->button[button] == 0) {
            continue;
        }
        for (i = 0; i < (int)(sizeof(k_modifier_checks) / sizeof(k_modifier_checks[0])); i++) {
            if (k_modifier_checks[i].mask == masks->button[button]) {
                masks->modifier_flag[button] = k_modifier_checks[i].flag;
                break;
            }
        }
    }
}

int key_learn_masks(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout, KeyMasks *masks) {
    int i;
    int learned = 0;
    memset(masks, 0, sizeof(*masks));
    for (i = 0; i < (int)(sizeof(k_learn) / sizeof(k_learn[0])); i++) {
        uint32_t object = 0;
        KeyEntrySnap snap;
        int kb = k_learn[i].kb;
        if (kb < 0 || kb >= KEY_TABLE_LEN) {
            continue;
        }
        if (!read_u32(mem, pointers + (uintptr_t)kb * 4u, &object) || object == 0) {
            continue;
        }
        if (!key_read_entry(mem, object, layout, &snap)) {
            continue;
        }
        if ((snap.flag & 1u) == 0) {
            continue;
        }
        assign_mask(masks, k_learn[i].button, snap.pad);
    }
    /* If confirm already shares jump's button, or B landed on another face
     * button, learn B from interact. */
    if (masks->button[BTN_B] == 0 || masks->button[BTN_B] == masks->button[BTN_A] ||
        (masks->button[BTN_Y] && masks->button[BTN_B] == masks->button[BTN_Y]) ||
        (masks->button[BTN_X] && masks->button[BTN_B] == masks->button[BTN_X])) {
        uint32_t object = 0;
        KeyEntrySnap snap;
        masks->button[BTN_B] = 0;
        if (read_u32(mem, pointers + 0x02u * 4u, &object) && object &&
            key_read_entry(mem, object, layout, &snap) && (snap.flag & 1u) &&
            snap.pad != masks->button[BTN_A] && snap.pad != masks->button[BTN_Y] &&
            snap.pad != masks->button[BTN_X]) {
            assign_mask(masks, BTN_B, snap.pad);
        }
    }
    for (i = 0; i < PAD_BTN_COUNT; i++) {
        if (masks->button[i]) {
            learned++;
        }
    }
    learn_fallback_masks(masks);
    learn_modifier_flags(masks);
    masks->ready = learned >= 6 && masks->button[BTN_A] && masks->button[BTN_B] &&
                   masks->button[BTN_A] != masks->button[BTN_B] &&
                   (!masks->button[BTN_Y] || masks->button[BTN_Y] != masks->button[BTN_B]) &&
                   (!masks->button[BTN_X] || masks->button[BTN_X] != masks->button[BTN_B]);
    return masks->ready;
}

uint32_t pad_chord_mask(PadChord chord, const KeyMasks *masks) {
    int button;
    uint32_t mask = 0;
    int has_face = 0;
    if (pad_chord_is_keep(chord) || !masks) {
        return 0;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if ((chord.buttons & pad_button_bit(button)) && !pad_button_is_modifier(button)) {
            has_face = 1;
            break;
        }
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if ((chord.buttons & pad_button_bit(button)) == 0) {
            continue;
        }
        if (has_face && pad_button_is_modifier(button)) {
            continue;
        }
        mask |= masks->button[button];
    }
    return mask;
}

uint16_t pad_mask_buttons(uint32_t mask, const KeyMasks *masks) {
    int button;
    uint16_t buttons = 0;
    if (!masks || !mask) {
        return 0;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        uint32_t bits = masks->button[button];
        if (bits && (mask & bits) == bits) {
            buttons |= pad_button_bit(button);
        }
    }
    return buttons;
}

uint16_t pad_chord_flags(PadChord chord, const KeyMasks *masks, int second) {
    int button;
    uint16_t flags;
    int has_face = 0;
    if (pad_chord_is_keep(chord) || chord.buttons == 0 || !masks) {
        return 0;
    }
    flags = second ? 0x0100u : 0x0001u;
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        if ((chord.buttons & pad_button_bit(button)) && !pad_button_is_modifier(button)) {
            has_face = 1;
            break;
        }
    }
    if (!has_face) {
        return flags;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        uint16_t flag;
        if ((chord.buttons & pad_button_bit(button)) == 0 || !pad_button_is_modifier(button)) {
            continue;
        }
        flag = masks->modifier_flag[button];
        if (flag == 0) {
            continue;
        }
        flags |= second ? (uint16_t)(flag << 8) : flag;
    }
    return flags;
}

static int write_entry(const KeyMem *mem, uintptr_t object, const KeyLayout *layout, const KeyEntrySnap *snap) {
    /* Write the masks before the valid bit so the game never samples a new flag with the old mask. */
    return mem->write(mem->ctx, object + (uintptr_t)layout->pad_off, &snap->pad, sizeof(snap->pad)) &&
           mem->write(mem->ctx, object + (uintptr_t)layout->pad2_off, &snap->pad2, sizeof(snap->pad2)) &&
           mem->write(mem->ctx, object + (uintptr_t)layout->flag_off, &snap->flag, sizeof(snap->flag));
}

static uint16_t snap_face_buttons(const KeyEntrySnap *snap, const KeyMasks *masks) {
    uint16_t face = 0;
    int button;
    if (!snap || !masks || !(snap->flag & 0x0001u)) {
        return 0;
    }
    for (button = 0; button < PAD_BTN_COUNT; button++) {
        uint32_t mask = masks->button[button];
        if (!pad_button_is_modifier(button) && mask != 0 && (snap->pad & mask) == mask) {
            face |= pad_button_bit(button);
        }
    }
    return face;
}

int key_effective_bind(const PadConfig *cfg, int action, const KeyMasks *masks, const KeyEntrySnap *original_entry,
                       PadBind *out) {
    PadBind scratch;
    return pad_effective_bind(cfg, action, snap_face_buttons(original_entry, masks), out ? out : &scratch);
}

static int apply_follow_ups(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout,
                            const KeyEntrySnap *original);

int key_apply_table(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout,
                    const KeyMasks *masks, const PadConfig *cfg,
                    const KeyEntrySnap *original) {
    int action;
    if (!masks || !masks->ready || !cfg) {
        return 0;
    }
    if (!cfg->enabled) {
        return original ? key_restore_table(mem, pointers, layout, original) : 1;
    }
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        for (which = 0; which < pad_action_kb_count(action); which++) {
            int kb = pad_action_kb_at(action, which);
            uint32_t object = 0;
            KeyEntrySnap snap;
            KeyEntrySnap next;
            PadBind effective;
            const PadBind *bind = &effective;
            if (kb < 0 || kb >= KEY_TABLE_LEN) {
                continue;
            }
            if (!key_table_entry(mem, pointers, layout, kb, &object)) {
                if (kb >= KEY_TABLE_BASE_LEN) {
                    continue;
                }
                return 0;
            }
            if (!key_read_entry(mem, object, layout, &snap)) {
                return 0;
            }
            if (!key_effective_bind(cfg, action, masks, original ? &original[kb] : NULL, &effective)) {
                if (key_entry_mirrors_primary(action, which, original)) {
                    const KeyEntrySnap *primary = &original[pad_action_kb_at(action, 0)];
                    next = snap;
                    next.pad = primary->pad;
                    next.pad2 = primary->pad2;
                    next.flag = (uint16_t)((snap.flag & (uint16_t)~0x7F7Fu) | (primary->flag & 0x7F7Fu));
                    if ((next.flag != snap.flag || next.pad != snap.pad || next.pad2 != snap.pad2) &&
                        !write_entry(mem, object, layout, &next)) {
                        return 0;
                    }
                    continue;
                }
                if (original && (snap.flag != original[kb].flag || snap.pad != original[kb].pad ||
                                 snap.pad2 != original[kb].pad2)) {
                    if (!write_entry(mem, object, layout, &original[kb])) {
                        return 0;
                    }
                }
                continue;
            }
            next = snap;
            next.pad = pad_chord_mask(bind->chord[0], masks);
            next.pad2 = 0;
            next.flag = (uint16_t)(snap.flag & (uint16_t)~0x7F7Fu);
            if (bind->chord[0].buttons != 0) {
                next.flag |= pad_chord_flags(bind->chord[0], masks, 0);
            }
            if (bind->chord[1].buttons != 0 && !pad_chord_is_keep(bind->chord[1])) {
                next.pad2 = pad_chord_mask(bind->chord[1], masks);
                next.flag |= pad_chord_flags(bind->chord[1], masks, 1);
            }
            if (next.flag != snap.flag || next.pad != snap.pad || next.pad2 != snap.pad2) {
                if (!write_entry(mem, object, layout, &next)) {
                    return 0;
                }
            }
        }
    }
    return apply_follow_ups(mem, pointers, layout, original);
}

/* Runs after the action slots are written, so a follow-up copies the buttons
 * its action's slot now holds. */
static int apply_follow_ups(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout,
                            const KeyEntrySnap *original) {
    int i;
    for (i = 0; i < key_follow_up_count(); i++) {
        int kb = key_follow_up_at(i);
        int primary = key_follow_up_primary(kb, original);
        uint32_t object = 0;
        uint32_t primary_object = 0;
        KeyEntrySnap snap;
        KeyEntrySnap from;
        KeyEntrySnap next;
        if (!original || !key_table_entry(mem, pointers, layout, kb, &object) ||
            !key_read_entry(mem, object, layout, &snap)) {
            continue;
        }
        if (primary < 0) {
            next = original[kb];
        } else {
            if (!key_table_entry(mem, pointers, layout, primary, &primary_object) ||
                !key_read_entry(mem, primary_object, layout, &from)) {
                continue;
            }
            next = snap;
            next.pad = from.pad;
            next.pad2 = from.pad2;
            next.flag = (uint16_t)((snap.flag & (uint16_t)~0x7F7Fu) | (from.flag & 0x7F7Fu));
        }
        if ((next.flag != snap.flag || next.pad != snap.pad || next.pad2 != snap.pad2) &&
            !write_entry(mem, object, layout, &next)) {
            return 0;
        }
    }
    return 1;
}

int key_restore_table(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout,
                      const KeyEntrySnap *original) {
    int kb;
    if (!original) {
        return 0;
    }
    for (kb = 0; kb < KEY_TABLE_LEN; kb++) {
        uint32_t object = 0;
        if (!key_table_entry(mem, pointers, layout, kb, &object)) {
            if (kb >= KEY_TABLE_BASE_LEN) {
                continue;
            }
            return 0;
        }
        if (!write_entry(mem, object, layout, &original[kb])) {
            return 0;
        }
    }
    return 1;
}

int pad_setting_matches(const uint32_t *setting, const KeyMasks *masks) {
    if (!setting || !masks || !masks->ready) {
        return 0;
    }
    if (setting[0x1B] != masks->button[BTN_A]) {
        return 0;
    }
    if (setting[0x00] != masks->button[BTN_B] && setting[0x00] != masks->button[BTN_A]) {
        return 0;
    }
    if (masks->button[BTN_X] && setting[0x09] != masks->button[BTN_X]) {
        return 0;
    }
    if (masks->button[BTN_LB] && setting[0x08] != masks->button[BTN_LB]) {
        return 0;
    }
    if (masks->button[BTN_START] && setting[0x02] != masks->button[BTN_START]) {
        return 0;
    }
    if (masks->button[BTN_Y] && setting[0x0A] != masks->button[BTN_Y]) {
        return 0;
    }
    /* Shipped touch and lift share one button. A table that disagrees is not
     * the live pad-setting block. */
    if (setting[0x20] && setting[0x24] && setting[0x20] != setting[0x24]) {
        return 0;
    }
    if (masks->button[BTN_B] && setting[0x20] && setting[0x20] != masks->button[BTN_B] &&
        setting[0x20] != masks->button[BTN_A]) {
        return 0;
    }
    return 1;
}

int pad_setting_apply(uint32_t *setting, const KeyMasks *masks, const PadConfig *cfg, const uint32_t *original) {
    int action;
    if (!setting || !masks || !cfg) {
        return 0;
    }
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        for (which = 0; which < pad_action_pad_slot_count(action); which++) {
            int slot = pad_action_pad_slot_at(action, which);
            uint32_t mask;
            if (slot < 0 || slot >= PAD_SETTING_COUNT) {
                continue;
            }
            if (pad_chord_is_keep(cfg->bind[action].chord[0])) {
                if (original) {
                    setting[slot] = original[slot];
                }
                continue;
            }
            if (!cfg->enabled) {
                continue;
            }
            mask = pad_chord_mask(cfg->bind[action].chord[0], masks);
            if (cfg->bind[action].chord[1].buttons != 0 && !pad_chord_is_keep(cfg->bind[action].chord[1])) {
                mask |= pad_chord_mask(cfg->bind[action].chord[1], masks);
            }
            setting[slot] = mask;
        }
    }
    return 1;
}
