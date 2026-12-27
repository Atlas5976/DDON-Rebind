#ifndef KEYTABLE_H
#define KEYTABLE_H

#include "padbind.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Tables are validated on their first 130 slots. The client defines 133, and
 * the last three (chat memo, Ruin Blade, Will Marker) are used only when
 * they hold key entries of their own. */
#define KEY_TABLE_BASE_LEN 130
#define KEY_TABLE_LEN 133
#define KEY_OBJECT_SIZE 44
#define KEY_LINKING_THROW 0x19
/* cpInputPad reads CATAPULT_CANCEL into the bit after Linking Throw's, where
 * the keyboard input reads Linking Throw twice. No Key Config row names it. */
#define KEY_CATAPULT_CANCEL 0x1A
#define PAD_SETTING_COUNT 57

typedef struct KeyLayout {
    int kbc_off;
    int flag_off;
    int pad_off;
    int pad2_off;
    int object_size;
} KeyLayout;

typedef struct KeyMem {
    int (*read)(void *ctx, uintptr_t addr, void *dst, size_t size);
    int (*write)(void *ctx, uintptr_t addr, const void *src, size_t size);
    void *ctx;
} KeyMem;

typedef struct KeyMasks {
    uint32_t button[PAD_BTN_COUNT];
    uint16_t modifier_flag[PAD_BTN_COUNT];
    int ready;
} KeyMasks;

typedef struct KeyEntrySnap {
    uint16_t flag;
    uint32_t pad;
    uint32_t pad2;
} KeyEntrySnap;

const KeyLayout *key_layout_candidates(int *count);
int key_table_index_matches(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout);
int key_table_valid(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout);
int key_read_entry(const KeyMem *mem, uintptr_t object, const KeyLayout *layout, KeyEntrySnap *snap);
int key_table_entry(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout, int kb, uint32_t *object);
/* An extra slot the game ships unbound follows its action's first slot while that action keeps its default. */
int key_entry_mirrors_primary(int action, int which, const KeyEntrySnap *original);
/* CATAPULT_CANCEL follows Linking Throw's slot while the client ships both on the same buttons. */
int key_catapult_cancel_follows(const KeyEntrySnap *original);
int key_snap_equal(const KeyEntrySnap *left, const KeyEntrySnap *right);
int key_learn_masks(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout, KeyMasks *masks);
int key_effective_bind(const PadConfig *cfg, int action, const KeyMasks *masks, const KeyEntrySnap *original_entry,
                       PadBind *out);
int key_apply_table(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout,
                    const KeyMasks *masks, const PadConfig *cfg,
                    const KeyEntrySnap *original);
int key_restore_table(const KeyMem *mem, uintptr_t pointers, const KeyLayout *layout,
                      const KeyEntrySnap *original);
int pad_setting_matches(const uint32_t *setting, const KeyMasks *masks);
int pad_setting_apply(uint32_t *setting, const KeyMasks *masks, const PadConfig *cfg, const uint32_t *original);
uint32_t pad_chord_mask(PadChord chord, const KeyMasks *masks);
/* The buttons a pad setting mask names, the inverse of pad_chord_mask. */
uint16_t pad_mask_buttons(uint32_t mask, const KeyMasks *masks);
uint16_t pad_chord_flags(PadChord chord, const KeyMasks *masks, int second);

#ifdef __cplusplus
}
#endif

#endif
