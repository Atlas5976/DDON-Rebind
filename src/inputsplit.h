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

#endif
