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
int key_snap_query(const KeyEntrySnap *snap, const KeyMasks *masks, int get_type, const PadState *now,
                   const PadState *before, int trigger_threshold);

#endif
