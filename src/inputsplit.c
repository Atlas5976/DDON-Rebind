#include "inputsplit.h"

#include <string.h>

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

int key_snap_bind(const KeyEntrySnap *snap, const KeyMasks *masks, PadBind *bind) {
    if (!bind) {
        return 0;
    }
    bind->chord[1].buttons = 0;
    if (!chord_from_snap(snap, masks, &bind->chord[0])) {
        return 0;
    }
    if (snap->pad2 && (snap->flag & 0x0100u)) {
        KeyEntrySnap second = *snap;
        second.pad = snap->pad2;
        second.flag = (uint16_t)(snap->flag >> 8);
        chord_from_snap(&second, masks, &bind->chord[1]);
    }
    return 1;
}

int key_snap_query(const KeyEntrySnap *snap, const KeyMasks *masks, int get_type, const PadState *now,
                   const PadState *before, int trigger_threshold) {
    PadBind bind;
    if (!key_snap_bind(snap, masks, &bind)) {
        return 0;
    }
    return pad_bind_query(&bind, get_type, now, before, trigger_threshold);
}

void chord_table_build(ChordTable *table, const PadConfig *cfg, const KeyMasks *masks, const KeyEntrySnap *original) {
    int action;
    if (!table) {
        return;
    }
    memset(table, 0, sizeof(*table));
    if (!cfg || !masks || !masks->ready || !cfg->enabled) {
        return;
    }
    table->trigger_threshold = cfg->trigger_threshold;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        int which;
        uint8_t group = pad_action_tab(action) == PAD_TAB_MENUS ? CHORD_GROUP_MENU : CHORD_GROUP_FIELD;
        for (which = 0; which < pad_action_kb_count(action); which++) {
            int kb = pad_action_kb_at(action, which);
            const KeyEntrySnap *snap;
            PadBind bind;
            int i;
            if (kb < 0 || kb >= KEY_TABLE_LEN) {
                continue;
            }
            snap = original ? &original[kb] : NULL;
            if (key_entry_mirrors_primary(action, which, original)) {
                snap = &original[pad_action_kb_at(action, 0)];
            }
            if (!key_effective_bind(cfg, action, masks, snap, &bind)) {
                if (!snap) {
                    continue;
                }
                memset(&bind, 0, sizeof(bind));
                chord_from_snap(snap, masks, &bind.chord[0]);
                if (snap->pad2 && (snap->flag & 0x0100u)) {
                    KeyEntrySnap second = *snap;
                    second.pad = snap->pad2;
                    second.flag = (uint16_t)(snap->flag >> 8);
                    chord_from_snap(&second, masks, &bind.chord[1]);
                }
            }
            for (i = 0; i < PAD_CHORD_ALT; i++) {
                table->chord[kb][i] = pad_chord_is_keep(bind.chord[i]) ? 0 : bind.chord[i].buttons;
            }
            table->group[kb] = group;
        }
    }
    for (action = 0; action < key_follow_up_count(); action++) {
        int kb = key_follow_up_at(action);
        int primary = key_follow_up_primary(kb, original);
        if (primary >= 0) {
            memcpy(table->chord[kb], table->chord[primary], sizeof(table->chord[kb]));
            table->group[kb] = table->group[primary];
        }
    }
    table->ready = 1;
}

int chord_table_yields_to_touch(const ChordTable *table, int kb, uint16_t held) {
    int i;
    int j;
    if (!table || !table->ready || kb == KEY_TOUCH || kb < 0 || kb >= KEY_TABLE_LEN ||
        table->group[kb] != CHORD_GROUP_FIELD) {
        return 0;
    }
    for (i = 0; i < PAD_CHORD_ALT; i++) {
        uint16_t chord = table->chord[kb][i];
        if (chord == 0 || (chord & held) != chord) {
            continue;
        }
        for (j = 0; j < PAD_CHORD_ALT; j++) {
            if (table->chord[KEY_TOUCH][j] == chord) {
                return 1;
            }
        }
    }
    return 0;
}

int key_is_menu_shortcut(int kb) {
    return kb >= KEY_MENU_SHORTCUT_FIRST && kb <= KEY_MENU_SHORTCUT_LAST;
}

int chord_table_yields_to_menu_shortcut(const ChordTable *table, int kb, uint16_t held) {
    int i;
    if (!table || !table->ready || (kb != KEY_CHAT && kb != KEY_SELECT)) {
        return 0;
    }
    for (i = 0; i < PAD_CHORD_ALT; i++) {
        uint16_t chord = table->chord[kb][i];
        int other;
        if (chord == 0 || (chord & held) != chord) {
            continue;
        }
        for (other = KEY_MENU_SHORTCUT_FIRST; other <= KEY_MENU_SHORTCUT_LAST; other++) {
            int j;
            for (j = 0; j < PAD_CHORD_ALT; j++) {
                if (table->chord[other][j] == chord) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* The client checks that a binding's own modifiers are held but never that
 * other modifiers are up, so X also fires while RT+X is pressed. A chord is
 * set aside when a longer chord on the same button is fully held. */
int chord_table_shadowed(const ChordTable *table, int kb, uint16_t held) {
    uint16_t modifiers = pad_modifier_bits();
    int active = 0;
    int i;
    if (!table || !table->ready || kb < 0 || kb >= KEY_TABLE_LEN || table->group[kb] == CHORD_GROUP_NONE) {
        return 0;
    }
    for (i = 0; i < PAD_CHORD_ALT; i++) {
        uint16_t chord = table->chord[kb][i];
        int other;
        int shadowed = 0;
        if (chord == 0 || (chord & held) != chord) {
            continue;
        }
        if ((chord & (uint16_t)~modifiers) == 0) {
            return 0;
        }
        active = 1;
        for (other = 0; other < KEY_TABLE_LEN && !shadowed; other++) {
            int j;
            if (other == kb || table->group[other] != table->group[kb]) {
                continue;
            }
            for (j = 0; j < PAD_CHORD_ALT; j++) {
                uint16_t longer = table->chord[other][j];
                uint16_t extra = (uint16_t)(longer & (uint16_t)~chord);
                if (longer != 0 && (longer & chord) == chord && extra != 0 && (extra & (uint16_t)~modifiers) == 0 &&
                    (longer & held) == longer) {
                    shadowed = 1;
                    break;
                }
            }
        }
        if (!shadowed) {
            return 0;
        }
    }
    return active;
}
