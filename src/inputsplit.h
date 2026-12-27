#ifndef INPUTSPLIT_H
#define INPUTSPLIT_H

#include "keytable.h"

/* nKeyCustom::GET_TYPE values used by the client. */
enum {
    PAD_GET_ON = 0,
    PAD_GET_OLD = 1,
    PAD_GET_TRG = 2,
    PAD_GET_REL = 3,
    PAD_GET_CHG = 4,
    PAD_GET_REP = 5
};

int pad_bind_query(const PadBind *bind, int get_type, const PadState *now, const PadState *before,
                   int trigger_threshold);
/* The pad binding a client key-custom entry holds. */
int key_snap_bind(const KeyEntrySnap *snap, const KeyMasks *masks, PadBind *bind);
int key_snap_query(const KeyEntrySnap *snap, const KeyMasks *masks, int get_type, const PadState *now,
                   const PadState *before, int trigger_threshold);

/* Key-custom entry the client reads for Interact (and, paired, Grab). */
#define KEY_TOUCH 0x02
/* Chat's entries, and the field menu shortcuts the client checks on release. */
#define KEY_CHAT 0x39
#define KEY_SELECT 0x50
#define KEY_MENU_SHORTCUT_FIRST 0x2F
#define KEY_MENU_SHORTCUT_LAST 0x36
/* High Scepter's Ruin Blade: pressed once to aim, and again while aiming to fire. */
#define KEY_RUIN_BLADE 0x83

enum {
    CHORD_GROUP_NONE = 0,
    CHORD_GROUP_FIELD,
    CHORD_GROUP_MENU
};

typedef struct ChordTable {
    uint16_t chord[KEY_TABLE_LEN][PAD_CHORD_ALT];
    uint8_t group[KEY_TABLE_LEN];
    int trigger_threshold;
    int ready;
} ChordTable;

void chord_table_build(ChordTable *table, const PadConfig *cfg, const KeyMasks *masks, const KeyEntrySnap *original);
int chord_table_shadowed(const ChordTable *table, int kb, uint16_t held);
/* While an Interact prompt is up, a field action whose held chord is also an
 * Interact chord gives way to Interact. */
int chord_table_yields_to_touch(const ChordTable *table, int kb, uint16_t held);
/* The client skips its menu shortcuts while chat is open, so Chat gives way
 * to a menu shortcut bound to exactly the same buttons. */
int chord_table_yields_to_menu_shortcut(const ChordTable *table, int kb, uint16_t held);
int key_is_menu_shortcut(int kb);

#endif
