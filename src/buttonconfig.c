#include "buttonconfig.h"

#include "capture.h"
#include "codepatch.h"
#include "codesig.h"
#include "gamehook.h"
#include "inputhook.h"
#include "runtime.h"
#include "x86stub.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define THISCALL __attribute__((thiscall))

/* uGUIKeyConfig layout, from the PC client's own accesses. */
#define KC_CATEGORY_CURSOR 0x1DF0u
#define KC_KEY_CURSOR 0x2490u
#define KC_CURSOR_INDEX 0x6A8u
#define KC_KEY_LIST 0x2370u
#define KC_EDIT_KEY 0x25C0u
#define KC_UNDO_SLOTS 0x259u
#define KC_UNDO_SLOT_BYTES 16u
#define KC_UNDO_CATEGORIES 3u
#define KC_MODE_LIST 3u
#define KC_MESSAGE_TITLE 0u
#define KC_MESSAGE_TITLE_JP 1u
#define KC_MESSAGE_DEFAULT_KEYS 3u
#define KC_MESSAGE_FIXED_KEY 6u
#define KC_MESSAGE_DESCRIPTION 4u
#define KC_MESSAGE_MODIFIER_NOTE 11u
#define KC_MESSAGE_PRESS_KEY 12u
#define KC_MESSAGE_BLANK_KEYS 14u
#define KC_TITLE_KEY "kc_title_en"
#define SUB_MENU_KEY "msg_SUB_MENU_KEYCONFIG_CHANGE_BLANK"
#define SUB_MENU_MESSAGE_BLANK 59u
#define SUB_MENU_MESSAGE_REVERT 60u
#define SUB_MENU_MESSAGE_DEFAULT 61u
#define VOCATION_ROWS_SHOWN 6u

#define CAT_JOB 1
#define CAT_OPTIONS PAD_TAB_OPTIONS
#define CAT_COUNT PAD_TAB_COUNT

#define KEY_DEFAULT 0xFFFFu
#define KEY_OPTION_OFF 0xFFFEu
#define KEY_OPTION_ON 0xFFFDu
#define CAPTURE_IDLE_MS 300u
/* Pixel size for words drawn in a key cell or on the window's buttons; the
 * client sizes those for one or two icons. */
#define SMALL_TEXT "<SIZE 14>"
#define SMALL_TEXT_END "</SIZE>"
#define OVERRIDE_TEXT "<COL ffdc78>"
#define OVERRIDE_TEXT_END "</COL>"
#define WARNING_TEXT "<COL ff5a50>"
#define WARNING_TEXT_END "</COL>"

typedef struct NativeObject {
    const void *const *vtable;
} NativeObject;

typedef uint8_t(THISCALL *GuiTestFn)(uint32_t gui);
typedef void(THISCALL *GuiObjectFn)(uint32_t gui, const NativeObject *object);
typedef uint8_t(THISCALL *GuiShowFn)(uint32_t gui);
typedef void(THISCALL *ListSetKeyFn)(uint32_t list, uint32_t index, uint32_t key);
typedef void(THISCALL *SetModeFn)(uint32_t gui, uint32_t mode);
typedef void(THISCALL *UndoPushFn)(uint32_t slot, uint32_t key, uint32_t index);
typedef void(THISCALL *AddMessageFn)(uint32_t pulldown, const char *text, uint32_t enabled);
typedef void(THISCALL *SetVisibleFn)(uint32_t pulldown, uint32_t count);
typedef void(THISCALL *SetTextFn)(uint32_t message, const char *text, uint32_t length);
typedef int32_t(THISCALL *MessageIndexFn)(uint32_t gmd, const char *key);
typedef void(THISCALL *OnCloseFn)(uint32_t handler, uint32_t gui);
typedef void(THISCALL *ListReleaseFn)(uint32_t list);
typedef void(THISCALL *PopupResetFn)(uint32_t popup);
typedef void(THISCALL *PopupOpenFn)(uint32_t popup, uint32_t gui);
typedef void(THISCALL *GuiLockFn)(uint32_t gui, uint32_t locked);
typedef uint32_t(THISCALL *PlayerFn)(uint32_t manager);
typedef uint8_t(__cdecl *PlayerJobFn)(uint32_t player);
typedef int32_t(THISCALL *PlayerActionFn)(uint32_t player);

typedef struct UndoRecord {
    int valid;
    int voc;
    int action;
    int option;
    int had_override;
    int option_value;
    PadBind bind;
} UndoRecord;

typedef struct Edit {
    int voc;
    int cat;
    int row;
    int kind;
    uint16_t code;
    const UndoRecord *undo;
} Edit;

enum {
    EDIT_SET = 0,
    EDIT_RESET,
    EDIT_RESET_ALL,
    EDIT_BLANK_ALL,
    EDIT_UNDO,
    EDIT_REVERT
};

/* Row pop-up entries, in the order the client lists them. */
enum {
    SUB_MENU_BLANK = 0,
    SUB_MENU_REVERT,
    SUB_MENU_DEFAULT
};

enum {
    MESSAGES_OTHER = 0,
    MESSAGES_KEY_CONFIG,
    MESSAGES_SUB_MENU
};

typedef struct MessageKind {
    uint32_t gmd;
    int kind;
} MessageKind;

static void (*g_log)(const char *line);
static int g_ready;

static GuiTestFn g_is_showable;
static GuiObjectFn g_set_categories;
static GuiObjectFn g_set_keys;
static GuiObjectFn g_set_handler;
static GuiObjectFn g_refresh_keys;
static GuiShowFn g_show;
static ListSetKeyFn g_list_set_key;
static SetModeFn g_set_mode;
static UndoPushFn g_undo_push;
static AddMessageFn g_add_message;
static SetVisibleFn g_set_visible;
static SetTextFn g_set_text;
static MessageIndexFn g_message_index;
static ListReleaseFn g_release_slots;
static uint32_t g_pulldown_disp;

static PopupResetFn g_popup_reset;
static PopupOpenFn g_popup_open;
static GuiLockFn g_gui_lock;
static uint32_t g_popup_root;
static uint32_t g_popup_offset;
static int32_t g_menu_state_disp;
static uint32_t g_menu_state_popup;
static uint32_t g_player_root;
static PlayerFn g_player;
static PlayerJobFn g_player_job;
static PlayerActionFn g_player_action;
static uint32_t g_human_job;
static uint32_t g_data_job;
static int g_sub_menu_ready;
static int g_close_ready;
static int g_y_held;
static int g_sub_cat;
static int g_sub_row;

static volatile uint8_t g_pending;
static volatile uint32_t g_gui;
static uint32_t g_menu;
static int g_voc;
static PadConfig g_view;
static PadConfig g_opened;
static int g_opened_ready;
static UndoRecord g_undo[CAT_COUNT];
static PadCapture g_capture;
static uint32_t g_capture_gui;
static DWORD g_capture_seen;
static MessageKind g_message_kinds[12];
static unsigned g_message_next;

static NativeObject g_categories;
static NativeObject g_keys;
static NativeObject g_handler;

static void log_text(const char *text) {
    if (g_log) {
        g_log(text);
    }
}

static uint32_t cursor_index(uint32_t gui, uint32_t cursor) {
    uint32_t item = *(volatile uint32_t *)(uintptr_t)(gui + cursor);
    return item ? *(volatile uint32_t *)(uintptr_t)(item + KC_CURSOR_INDEX) : 0;
}

static int row_count(int cat) {
    if (cat == CAT_OPTIONS) {
        return PAD_OPT_COUNT;
    }
    if (cat == CAT_JOB) {
        return pad_voc_job_actions(g_voc, NULL, 0);
    }
    return cat >= 0 && cat < CAT_COUNT ? pad_tab_action_count(cat) : 0;
}

static int row_action(int cat, int row) {
    int actions[PAD_ACT_COUNT];
    if (row < 0 || row >= row_count(cat) || cat == CAT_OPTIONS) {
        return -1;
    }
    if (cat == CAT_JOB) {
        pad_voc_job_actions(g_voc, actions, PAD_ACT_COUNT);
        return actions[row];
    }
    return pad_tab_action(cat, row);
}

static void reload_view(void) {
    PadConfig stored;
    if (pad_runtime_copy_config(&stored)) {
        pad_config_for_vocation(&stored, g_voc, &g_view);
    } else {
        pad_config_defaults(&g_view);
    }
}

static int shipped_bind(int action, PadBind *out) {
    if (gamehook_default_bind(action, out)) {
        return 1;
    }
    return pad_action_fallback(action, out) && !pad_chord_is_keep(out->chord[0]);
}

/* Custom skills only fire while their palette is held, so the palette leads
 * the face button the client recorded. */
static uint16_t with_palette(int action, uint16_t code) {
    int palette_action = pad_palette_action(action);
    uint16_t face = (uint16_t)(code & (uint16_t)~pad_modifier_bits());
    uint16_t palette;
    if (palette_action < 0 || face == 0) {
        return code;
    }
    palette = pad_palette_buttons(&g_view, palette_action);
    return palette ? (uint16_t)(face | palette) : code;
}

static uint16_t action_code(int action) {
    PadBind shipped;
    PadBind effective;
    uint16_t code = shipped_bind(action, &shipped) ? shipped.chord[0].buttons : 0;
    if (pad_effective_bind(&g_view, action, code, &effective) && !pad_chord_is_keep(effective.chord[0])) {
        return effective.chord[0].buttons;
    }
    return with_palette(action, code);
}

static uint16_t row_code(int cat, int row) {
    int action;
    if (cat == CAT_OPTIONS) {
        return pad_option_get(&g_view, row) ? KEY_OPTION_ON : KEY_OPTION_OFF;
    }
    action = row_action(cat, row);
    return action >= 0 ? action_code(action) : 0;
}

static const char *button_icon(int button) {
    static const char *const icons[PAD_BTN_COUNT] = {
        "<ICON PAD_RD>", "<ICON PAD_RR>", "<ICON PAD_RL>", "<ICON PAD_RU>",
        "<ICON PAD_L1>", "<ICON PAD_R1>", "<ICON PAD_L2>", "<ICON PAD_R2>",
        "<ICON PAD_L3>", "<ICON PAD_R3>", "<ICON PAD_START>", "<ICON PAD_BACK>",
        "<ICON PAD_K_UP>", "<ICON PAD_K_DOWN>", "<ICON PAD_LEFT>", "<ICON PAD_RIGHT>"};
    return button >= 0 && button < PAD_BTN_COUNT ? icons[button] : "";
}

static void format_code(uint16_t code, char *out, size_t size) {
    int pass;
    int button;
    out[0] = 0;
    if (code == 0 || code == KEY_DEFAULT) {
        lstrcpynA(out, "<ICON KB_BLANK>", (int)size);
        return;
    }
    if (code == KEY_OPTION_ON || code == KEY_OPTION_OFF) {
        lstrcpynA(out, code == KEY_OPTION_ON ? SMALL_TEXT "On" SMALL_TEXT_END : SMALL_TEXT "Off" SMALL_TEXT_END,
                  (int)size);
        return;
    }
    /* Modifiers lead, the way the client writes Shift and Ctrl before a key. */
    for (pass = 0; pass < 2; pass++) {
        for (button = 0; button < PAD_BTN_COUNT; button++) {
            if ((code & pad_button_bit(button)) && pad_button_is_modifier(button) == (pass == 0)) {
                strncat(out, button_icon(button), size - strlen(out) - 1);
            }
        }
    }
}

static const char *row_label(int cat, int row) {
    static char text[256];
    static char marked[300];
    const char *label;
    int action;
    if (cat == CAT_OPTIONS) {
        if (row == OPT_PALETTE_CHORDS) {
            snprintf(text, sizeof(text), "%s " SMALL_TEXT WARNING_TEXT "(advanced: bindings may break when off)" WARNING_TEXT_END
                     SMALL_TEXT_END,
                     pad_option_label(row));
            return text;
        }
        return pad_option_label(row);
    }
    action = row_action(cat, row);
    if (action < 0) {
        return "";
    }
    if (cat == CAT_JOB && g_voc <= 0) {
        pad_voc_combined_label(action, 1, text, (int)sizeof(text));
        return text;
    }
    label = cat == CAT_JOB ? pad_voc_action_label(g_voc, action) : NULL;
    if (!label) {
        label = pad_action_label(action);
    }
    if (!pad_profile_overrides(&g_view, g_voc, action)) {
        return label;
    }
    /* Gold marks a binding this vocation sets over the shared layout. */
    snprintf(marked, sizeof(marked), OVERRIDE_TEXT "%s" OVERRIDE_TEXT_END, label);
    return marked;
}

static int row_serial(int cat, int row) {
    int serial = row + 1;
    int before;
    for (before = 0; before < cat && before < CAT_COUNT; before++) {
        serial += row_count(before);
    }
    return serial;
}

/* cCategoryListItems */
static NativeObject *THISCALL cat_destroy(NativeObject *self, uint32_t flags) {
    (void)flags;
    return self;
}

static uint32_t THISCALL cat_count(NativeObject *self) {
    (void)self;
    return CAT_COUNT;
}

static const char *THISCALL cat_name(NativeObject *self, uint32_t cat) {
    (void)self;
    return pad_tab_label((int)cat);
}

static uint32_t THISCALL cat_state(NativeObject *self, uint32_t cat) {
    (void)self;
    (void)cat;
    return 0;
}

static const void *const k_category_vtable[] = {
    (const void *)cat_destroy, (const void *)cat_count, (const void *)cat_name, (const void *)cat_state};

/* cKeyListItems */
static NativeObject *THISCALL key_destroy(NativeObject *self, uint32_t flags) {
    (void)flags;
    return self;
}

static const char *THISCALL key_group_name(NativeObject *self, uint32_t group) {
    (void)self;
    if ((int)group == CAT_JOB) {
        return pad_voc_name(g_voc);
    }
    return pad_tab_label((int)group);
}

static uint32_t THISCALL key_count(NativeObject *self, uint32_t cat) {
    (void)self;
    return (uint32_t)row_count((int)cat);
}

static uint32_t THISCALL key_group(NativeObject *self, uint32_t row, uint32_t cat) {
    (void)self;
    (void)row;
    return cat;
}

static uint32_t THISCALL key_serial(NativeObject *self, uint32_t row, uint32_t cat) {
    (void)self;
    return (uint32_t)row_serial((int)cat, (int)row);
}

static uint32_t *THISCALL key_get(NativeObject *self, uint32_t *out, uint32_t row, uint32_t cat) {
    (void)self;
    *out = row_code((int)cat, (int)row);
    return out;
}

static const char *THISCALL key_detail(NativeObject *self, uint32_t row, uint32_t cat) {
    (void)self;
    return row_label((int)cat, (int)row);
}

static uint32_t THISCALL key_state(NativeObject *self, uint32_t row, uint32_t cat) {
    (void)self;
    (void)row;
    (void)cat;
    return 0;
}

static int32_t THISCALL key_overlap(NativeObject *self, uint32_t row, uint32_t cat) {
    (void)self;
    (void)row;
    (void)cat;
    return -1;
}

static uint32_t THISCALL key_option(NativeObject *self, uint32_t row, uint32_t cat) {
    (void)self;
    (void)row;
    (void)cat;
    return 0;
}

static const void *const k_key_vtable[] = {
    (const void *)key_destroy, (const void *)key_group_name, (const void *)key_count,
    (const void *)key_group,   (const void *)key_serial,     (const void *)key_get,
    (const void *)key_detail,  (const void *)key_state,      (const void *)key_overlap,
    (const void *)key_option};

/* The client refreshes the list's display slots before it lays them out
 * again, so a slot left on a row past the new end would read a freed row. */
static void rebuild_rows(uint32_t gui) {
    reload_view();
    if (g_release_slots) {
        g_release_slots(gui + KC_KEY_SCROLL);
    }
    g_set_keys(gui, &g_keys);
}

static int same_marks(const PadConfig *a, const PadConfig *b) {
    int action;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (pad_profile_overrides(a, g_voc, action) != pad_profile_overrides(b, g_voc, action)) {
            return 0;
        }
    }
    return 1;
}

/* The client's refresh rereads each row's buttons but not its label, so a
 * change to which rows are marked as a vocation's own needs a rebuild, which
 * keeps the selected row. */
static void refresh_rows(uint32_t gui) {
    static PadConfig before;
    before = g_view;
    reload_view();
    if (!g_refresh_keys || !same_marks(&before, &g_view)) {
        rebuild_rows(gui);
        return;
    }
    g_refresh_keys(gui, &g_keys);
}

static void remember_undo(const PadConfig *cfg, const Edit *edit, UndoRecord *record) {
    memset(record, 0, sizeof(*record));
    record->valid = 1;
    record->voc = edit->voc;
    if (edit->cat == CAT_OPTIONS) {
        record->action = -1;
        record->option = edit->row;
        record->option_value = pad_option_get(cfg, edit->row);
        return;
    }
    record->action = row_action(edit->cat, edit->row);
    record->had_override = pad_profile_overrides(cfg, edit->voc, record->action);
    if (record->action >= 0) {
        record->bind = *pad_profile_bind(cfg, edit->voc, record->action);
    }
}

static void reset_row(PadConfig *cfg, int voc, int cat, int row) {
    int action;
    if (cat == CAT_OPTIONS) {
        pad_option_set(cfg, row, pad_option_default(row));
        return;
    }
    action = row_action(cat, row);
    if (action >= 0) {
        pad_profile_clear(cfg, voc, action);
    }
}

static int apply_edit(PadConfig *cfg, void *ctx) {
    const Edit *edit = ctx;
    PadBind bind;
    int row;
    int action;
    switch (edit->kind) {
    case EDIT_SET:
        if (edit->cat == CAT_OPTIONS) {
            pad_option_set(cfg, edit->row, edit->code == KEY_OPTION_ON);
            return 1;
        }
        action = row_action(edit->cat, edit->row);
        if (action < 0) {
            return 0;
        }
        memset(&bind, 0, sizeof(bind));
        bind.chord[0].buttons = edit->code;
        pad_profile_set(cfg, edit->voc, action, &bind);
        return 1;
    case EDIT_RESET:
        reset_row(cfg, edit->voc, edit->cat, edit->row);
        return 1;
    case EDIT_RESET_ALL:
    case EDIT_BLANK_ALL:
        for (row = 0; row < row_count(edit->cat); row++) {
            if (edit->kind == EDIT_RESET_ALL) {
                reset_row(cfg, edit->voc, edit->cat, row);
            } else if (edit->cat == CAT_OPTIONS) {
                pad_option_set(cfg, row, 0);
            } else if ((action = row_action(edit->cat, row)) >= 0) {
                memset(&bind, 0, sizeof(bind));
                pad_profile_set(cfg, edit->voc, action, &bind);
            }
        }
        return 1;
    case EDIT_UNDO:
        if (!edit->undo || !edit->undo->valid) {
            return 0;
        }
        if (edit->undo->action < 0) {
            pad_option_set(cfg, edit->undo->option, edit->undo->option_value);
        } else if (edit->undo->voc > 0 && !edit->undo->had_override) {
            pad_profile_clear(cfg, edit->undo->voc, edit->undo->action);
        } else {
            pad_profile_set(cfg, edit->undo->voc, edit->undo->action, &edit->undo->bind);
        }
        return 1;
    case EDIT_REVERT:
        if (!g_opened_ready) {
            return 0;
        }
        if (edit->cat == CAT_OPTIONS) {
            pad_option_set(cfg, edit->row, pad_option_get(&g_opened, edit->row));
            return 1;
        }
        action = row_action(edit->cat, edit->row);
        if (action < 0) {
            return 0;
        }
        if (edit->voc > 0 && !pad_profile_overrides(&g_opened, edit->voc, action)) {
            pad_profile_clear(cfg, edit->voc, action);
        } else {
            pad_profile_set(cfg, edit->voc, action, pad_profile_bind(&g_opened, edit->voc, action));
        }
        return 1;
    default:
        return 0;
    }
}

static int run_edit(int kind, int cat, int row, uint16_t code) {
    Edit edit;
    PadConfig stored;
    UndoRecord record;
    int ok;
    memset(&edit, 0, sizeof(edit));
    edit.voc = g_voc;
    edit.cat = cat;
    edit.row = row;
    edit.kind = kind;
    edit.code = code;
    if (cat < 0 || cat >= CAT_COUNT) {
        return 0;
    }
    if (kind == EDIT_UNDO) {
        record = g_undo[cat];
        edit.undo = &record;
    } else if ((kind == EDIT_SET || kind == EDIT_RESET || kind == EDIT_REVERT) && pad_runtime_copy_config(&stored)) {
        remember_undo(&stored, &edit, &record);
    } else {
        record.valid = 0;
    }
    ok = pad_runtime_edit(apply_edit, &edit);
    if (ok && kind != EDIT_UNDO) {
        g_undo[cat] = record;
    } else if (kind == EDIT_UNDO) {
        g_undo[cat].valid = 0;
    }
    if (!ok) {
        log_text("button config: could not save ddo_padbind.ini");
    }
    return ok;
}

/* cInputEventHandler */
static NativeObject *THISCALL on_destroy(NativeObject *self, uint32_t flags) {
    (void)flags;
    return self;
}

/* Every change is already saved, so the window closes the way the client's
 * does once its key sets pass, without the apply prompt or its warnings. */
static void close_window(uint32_t gui) {
    uint32_t handler = g_menu + KC_MENU_HANDLER;
    g_pending = 0;
    if (g_menu && g_close_ready && g_gui_lock) {
        *(volatile uint32_t *)(uintptr_t)(g_menu + KC_MENU_STATE) = KC_MENU_CLOSING;
        g_gui_lock(gui, 1);
    } else if (g_menu) {
        uint32_t close = code_read_u32(code_read_u32(handler) + 4);
        if (code_executable(close)) {
            ((OnCloseFn)(uintptr_t)close)(handler, gui);
        }
    }
    g_gui = 0;
}

static void THISCALL on_close(NativeObject *self, uint32_t gui) {
    (void)self;
    close_window(gui);
    log_text("button config: window closed");
}

/* Y applies and closes the window while it waits on the lists. */
static int __cdecl idle_frame(uint32_t gui) {
    PadState now;
    PadState before;
    int held = pad_runtime_pad_state(&now, &before) && (now.buttons & XINPUT_GAMEPAD_Y);
    int pressed = held && !g_y_held;
    g_y_held = held;
    if (!pressed || !g_close_ready || !g_gui_lock ||
        *(volatile uint32_t *)(uintptr_t)(gui + KC_WINDOW_MODE) == KC_MODE_INPUT ||
        *(volatile uint32_t *)(uintptr_t)(gui + KC_PULLDOWN_OPEN) != 0) {
        return 0;
    }
    close_window(gui);
    log_text("button config: applied and closed with Y");
    return 1;
}

static void THISCALL on_initialize(NativeObject *self, uint32_t gui, uint32_t cat) {
    (void)self;
    run_edit(EDIT_RESET_ALL, (int)cat, 0, 0);
    g_undo[cat < CAT_COUNT ? cat : 0].valid = 0;
    refresh_rows(gui);
}

static void THISCALL on_blank_all(NativeObject *self, uint32_t gui, uint32_t cat) {
    (void)self;
    run_edit(EDIT_BLANK_ALL, (int)cat, 0, 0);
    g_undo[cat < CAT_COUNT ? cat : 0].valid = 0;
    refresh_rows(gui);
}

static void THISCALL on_undo(NativeObject *self, uint32_t gui, uint32_t cat, uint32_t row, uint32_t key) {
    (void)self;
    (void)row;
    (void)key;
    if (cat < CAT_COUNT && g_undo[cat].valid && g_undo[cat].voc == g_voc) {
        run_edit(EDIT_UNDO, (int)cat, 0, 0);
    }
    refresh_rows(gui);
}

static void THISCALL on_apply(NativeObject *self, uint32_t gui, uint32_t cat) {
    (void)self;
    (void)gui;
    (void)cat;
}

static void THISCALL on_change_category(NativeObject *self, uint32_t gui, uint32_t cat) {
    (void)self;
    (void)cat;
    rebuild_rows(gui);
}

static void THISCALL on_change_key(NativeObject *self, uint32_t gui, uint32_t cat, uint32_t row, uint32_t key) {
    uint16_t code = (uint16_t)key;
    (void)self;
    run_edit(code == KEY_DEFAULT ? EDIT_RESET : EDIT_SET, (int)cat, (int)row, code);
    refresh_rows(gui);
}

static void THISCALL on_change_sort(NativeObject *self, uint32_t gui, uint32_t index) {
    char line[64];
    int voc = index <= PAD_VOC_COUNT ? (int)index : 0;
    (void)self;
    if (voc == g_voc) {
        return;
    }
    g_voc = voc;
    memset(g_undo, 0, sizeof(g_undo));
    snprintf(line, sizeof(line), "button config: showing %s", pad_voc_name(g_voc));
    log_text(line);
    rebuild_rows(gui);
}

/* Opens the client's row pop-up the way cMenuKeyConfig does; the choice
 * comes back through sub_menu_done instead of the client's key data. */
static int open_sub_menu(uint32_t gui, int cat, int row) {
    uint32_t root;
    uint32_t popup;
    if (!g_sub_menu_ready || !g_menu || cat < 0 || cat >= CAT_COUNT || row < 0 || row >= row_count(cat)) {
        return 0;
    }
    root = code_read_u32(g_popup_root);
    if (!root) {
        return 0;
    }
    popup = root + g_popup_offset;
    g_sub_cat = cat;
    g_sub_row = row;
    g_popup_reset(popup);
    *(volatile uint32_t *)(uintptr_t)(popup + KC_POPUP_STATE) = 0;
    g_popup_open(popup, gui);
    *(volatile uint8_t *)(uintptr_t)(popup + KC_POPUP_KEY_ROW) = 1;
    *(volatile uint8_t *)(uintptr_t)(popup + KC_POPUP_CAN_BLANK) = 1;
    *(volatile uint32_t *)(uintptr_t)(popup + KC_POPUP_CHOICE) = 0xFFFFFFFFu;
    *(volatile uint32_t *)(uintptr_t)(g_menu + KC_MENU_HANDLER + (uint32_t)g_menu_state_disp) = g_menu_state_popup;
    g_gui_lock(gui, 1);
    return 1;
}

static void THISCALL on_key_sub_menu(NativeObject *self, uint32_t gui, uint32_t cat, uint32_t row) {
    (void)self;
    if (open_sub_menu(gui, (int)cat, (int)row)) {
        return;
    }
    run_edit(EDIT_RESET, (int)cat, (int)row, 0);
    refresh_rows(gui);
}

static void THISCALL on_category_sub_menu(NativeObject *self, uint32_t gui, uint32_t cat) {
    (void)self;
    (void)gui;
    (void)cat;
}

static const void *const k_handler_vtable[] = {
    (const void *)on_destroy,         (const void *)on_close,        (const void *)on_initialize,
    (const void *)on_blank_all,       (const void *)on_undo,         (const void *)on_apply,
    (const void *)on_change_category, (const void *)on_change_key,   (const void *)on_change_sort,
    (const void *)on_key_sub_menu,    (const void *)on_category_sub_menu};

/* Returns -1 to let the client show its own Key Config. */
static int32_t __cdecl show_window(uint32_t menu, uint32_t gui) {
    if (!g_pending) {
        g_gui = 0;
        return -1;
    }
    if (!g_is_showable(gui)) {
        return 0;
    }
    g_pending = 0;
    g_gui = gui;
    g_menu = menu;
    g_voc = 0;
    memset(g_undo, 0, sizeof(g_undo));
    g_opened_ready = pad_runtime_copy_config(&g_opened);
    g_y_held = 1;
    g_set_categories(gui, &g_categories);
    rebuild_rows(gui);
    g_set_handler(gui, &g_handler);
    g_show(gui);
    log_text("button config: window open");
    return 1;
}

static void commit_edit(uint32_t gui, int cat, uint32_t row, uint32_t original, int kind, uint16_t code) {
    uint32_t slot = (uint32_t)cat < KC_UNDO_CATEGORIES ? (uint32_t)cat : 0;
    if (run_edit(kind, cat, (int)row, code)) {
        reload_view();
        g_undo_push(gui + (KC_UNDO_SLOTS + slot) * KC_UNDO_SLOT_BYTES, original, row);
    }
    g_list_set_key(gui + KC_KEY_LIST, row, row_code(cat, (int)row));
}

static void finish_input(uint32_t gui, int cat, uint32_t row, uint32_t original, int kind, uint16_t code) {
    commit_edit(gui, cat, row, original, kind, code);
    g_set_mode(gui, KC_MODE_LIST);
    refresh_rows(gui);
}

static void __cdecl sub_menu_done(uint32_t gui) {
    uint32_t root = code_read_u32(g_popup_root);
    int32_t choice;
    int cat = g_sub_cat;
    int row = g_sub_row;
    uint16_t before;
    if (!root || row < 0 || row >= row_count(cat)) {
        return;
    }
    choice = *(volatile int32_t *)(uintptr_t)(root + g_popup_offset + KC_POPUP_CHOICE);
    before = row_code(cat, row);
    switch (choice) {
    case SUB_MENU_BLANK:
        commit_edit(gui, cat, (uint32_t)row, before, EDIT_SET, cat == CAT_OPTIONS ? KEY_OPTION_OFF : 0);
        break;
    case SUB_MENU_REVERT:
        commit_edit(gui, cat, (uint32_t)row, before, EDIT_REVERT, 0);
        break;
    case SUB_MENU_DEFAULT:
        commit_edit(gui, cat, (uint32_t)row, before, EDIT_RESET, 0);
        break;
    default:
        return;
    }
    refresh_rows(gui);
}

static void cancel_input(uint32_t gui, uint32_t row, uint32_t original) {
    g_set_mode(gui, KC_MODE_LIST);
    g_list_set_key(gui + KC_KEY_LIST, row, original);
}

static void __cdecl move_input(uint32_t gui) {
    DWORD now = GetTickCount();
    int cat = (int)cursor_index(gui, KC_CATEGORY_CURSOR);
    uint32_t row = cursor_index(gui, KC_KEY_CURSOR);
    uint32_t original = *(volatile uint32_t *)(uintptr_t)(gui + KC_EDIT_KEY);
    PadState pad;
    PadState before;
    PadCaptureStatus status;
    if (g_capture_gui != gui || now - g_capture_seen > CAPTURE_IDLE_MS) {
        const PadConfig *cfg = pad_runtime_config();
        pad_capture_start(&g_capture, cfg ? cfg->trigger_threshold : 30);
        g_capture_gui = gui;
    }
    g_capture_seen = now;
    if (cat == CAT_OPTIONS) {
        g_capture_gui = 0;
        finish_input(gui, cat, row, original, EDIT_SET,
                     pad_option_get(&g_view, (int)row) ? KEY_OPTION_OFF : KEY_OPTION_ON);
        return;
    }
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
        g_capture_gui = 0;
        cancel_input(gui, row, original);
        return;
    }
    if ((GetAsyncKeyState(VK_DELETE) & 0x8000) || (GetAsyncKeyState(VK_BACK) & 0x8000)) {
        g_capture_gui = 0;
        finish_input(gui, cat, row, original, EDIT_SET, 0);
        return;
    }
    if (!pad_runtime_pad_state(&pad, &before)) {
        memset(&pad, 0, sizeof(pad));
    }
    status = pad_capture_update(&g_capture, &pad, now);
    if (status == PAD_CAPTURE_DONE) {
        g_capture_gui = 0;
        finish_input(gui, cat, row, original, EDIT_SET, g_capture.chord);
    } else if (status == PAD_CAPTURE_TIMEOUT) {
        g_capture_gui = 0;
        cancel_input(gui, row, original);
    }
}

static void __cdecl row_key(uint32_t item, uint32_t key) {
    char text[192];
    uint32_t message = *(volatile uint32_t *)(uintptr_t)(item + KC_ROW_MESSAGE);
    if (!message) {
        return;
    }
    format_code((uint16_t)key, text, sizeof(text));
    g_set_text(message, text, (uint32_t)strlen(text));
}

static int __cdecl fill_vocations(uint32_t gui) {
    uint32_t pulldown = gui + g_pulldown_disp;
    int voc;
    if (!g_pending && !g_gui) {
        return 0;
    }
    for (voc = 0; voc <= PAD_VOC_COUNT; voc++) {
        g_add_message(pulldown, pad_voc_name(voc), 1);
    }
    g_set_visible(pulldown, VOCATION_ROWS_SHOWN);
    return 1;
}

static void __cdecl job_changed(uint32_t job) {
    if (job >= 1 && job <= PAD_VOC_COUNT) {
        pad_runtime_set_job((int)job);
    }
}

#define JOB_POLL_MS 500u

/* setJobId only runs on a job change or when System Config applies, so the
 * job the player logs in with is read the way uGUIOption reads it. */
static uint32_t ready_player(void) {
    uint32_t manager = code_read_u32(g_player_root);
    uint32_t player;
    if (!manager) {
        return 0;
    }
    player = g_player(manager);
    if (!player || !code_readable(player + PLAYER_READY_FLAGS, 1) ||
        !(*(volatile uint8_t *)(uintptr_t)(player + PLAYER_READY_FLAGS) & 1u)) {
        return 0;
    }
    return player;
}

static void poll_job(void) {
    static DWORD last;
    DWORD now = GetTickCount();
    uint32_t player;
    if (now - last < JOB_POLL_MS) {
        return;
    }
    last = now;
    player = ready_player();
    if (!player) {
        return;
    }
    job_changed(g_player_job(player));
}

static int message_kind(uint32_t gmd) {
    unsigned i;
    int kind = MESSAGES_OTHER;
    if (!gmd) {
        return MESSAGES_OTHER;
    }
    for (i = 0; i < sizeof(g_message_kinds) / sizeof(g_message_kinds[0]); i++) {
        if (g_message_kinds[i].gmd == gmd) {
            return g_message_kinds[i].kind;
        }
    }
    if (g_message_index) {
        if (g_message_index(gmd, KC_TITLE_KEY) >= 0) {
            kind = MESSAGES_KEY_CONFIG;
        } else if (g_message_index(gmd, SUB_MENU_KEY) >= 0) {
            kind = MESSAGES_SUB_MENU;
        }
    }
    i = g_message_next++ % (sizeof(g_message_kinds) / sizeof(g_message_kinds[0]));
    g_message_kinds[i].gmd = gmd;
    g_message_kinds[i].kind = kind;
    return kind;
}

static const char *sub_menu_message(uint32_t index) {
    switch (index) {
    case SUB_MENU_MESSAGE_BLANK:
        return "Unbind";
    case SUB_MENU_MESSAGE_REVERT:
        return "Revert";
    case SUB_MENU_MESSAGE_DEFAULT:
        return g_voc > 0 ? "Use Shared Layout" : "Reset to Default";
    default:
        return NULL;
    }
}

const char *buttonconfig_message(uint32_t gmd, uint32_t index) {
    int kind;
    if (!g_pending && !g_gui) {
        return NULL;
    }
    kind = message_kind(gmd);
    if (kind == MESSAGES_SUB_MENU) {
        return sub_menu_message(index);
    }
    if (kind != MESSAGES_KEY_CONFIG) {
        return NULL;
    }
    switch (index) {
    case KC_MESSAGE_TITLE:
    case KC_MESSAGE_TITLE_JP:
        return "Button Config";
    case KC_MESSAGE_DEFAULT_KEYS:
        return SMALL_TEXT "Default Buttons" SMALL_TEXT_END;
    case KC_MESSAGE_FIXED_KEY:
        return "This button can't be changed";
    case KC_MESSAGE_DESCRIPTION:
        return "Action " SMALL_TEXT OVERRIDE_TEXT "(gold: vocation's own)" OVERRIDE_TEXT_END SMALL_TEXT_END;
    case KC_MESSAGE_MODIFIER_NOTE:
        return "Hold a shoulder button, trigger or stick button with another button to bind a combination.";
    case KC_MESSAGE_PRESS_KEY:
        return "Press the button or combination to set. Esc cancels, Delete clears.";
    case KC_MESSAGE_BLANK_KEYS:
        return SMALL_TEXT "Blank Buttons" SMALL_TEXT_END;
    default:
        return NULL;
    }
}

int buttonconfig_begin(void) {
    if (!g_ready) {
        return 0;
    }
    g_gui = 0;
    memset(g_message_kinds, 0, sizeof(g_message_kinds));
    g_pending = 1;
    log_text("button config: opening the Key Config window for the controller");
    return 1;
}

void buttonconfig_end(void) {
    g_pending = 0;
    g_gui = 0;
}

static uint32_t call_target(uintptr_t hit, size_t rel) {
    return x86_rel_target((const uint8_t *)(hit + rel), (uint32_t)(hit + rel));
}

static int find_one(const char *name, const char *pattern, uintptr_t *hit) {
    int matches = gamehook_find_code(pattern, NULL, NULL, hit);
    if (matches != 1) {
        char line[128];
        snprintf(line, sizeof(line), "button config: %s not found (matches=%d)", name, matches);
        log_text(line);
        return 0;
    }
    return 1;
}

static const uint8_t k_push_ecx = 0x51;

/* show_window(menu, gui); keeps the original path when it returns -1. */
static int hook_show(uintptr_t hit) {
    static const uint8_t push_gui[] = {0x51, 0xFF, 0x74, 0x24, 0x08, 0x51};
    static const uint8_t after[] = {0x83, 0xC4, 0x08, 0x59, 0x83, 0xF8, 0xFF};
    static const uint8_t ret4[] = {0xC2, 0x04, 0x00};
    static const uint8_t prologue[] = {0x83, 0xEC, 0x24, 0x53, 0x55};
    uint8_t *code = code_stub_space(64);
    X86Stub stub;
    size_t to_original;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, push_gui, sizeof(push_gui));
    x86_call(&stub, (uint32_t)(uintptr_t)show_window);
    x86_bytes(&stub, after, sizeof(after));
    to_original = x86_jcc_forward(&stub, X86_JE);
    x86_bytes(&stub, ret4, sizeof(ret4));
    x86_bind(&stub, to_original);
    x86_bytes(&stub, prologue, sizeof(prologue));
    x86_jmp(&stub, (uint32_t)(hit + SIG_KC_SHOW_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_KC_SHOW_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

/* move_input(gui) replaces input mode for our window only. */
static int hook_move_input(uintptr_t hit) {
    static const uint8_t cmp_ecx[] = {0x3B, 0x0D};
    static const uint8_t after[] = {0x83, 0xC4, 0x04, 0xC3};
    static const uint8_t prologue[] = {0x83, 0xEC, 0x24, 0x53, 0x56};
    uint8_t *code = code_stub_space(64);
    X86Stub stub;
    size_t to_original;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, cmp_ecx, sizeof(cmp_ecx));
    x86_u32(&stub, (uint32_t)(uintptr_t)&g_gui);
    to_original = x86_jcc_forward(&stub, X86_JNE);
    x86_bytes(&stub, &k_push_ecx, 1);
    x86_call(&stub, (uint32_t)(uintptr_t)move_input);
    x86_bytes(&stub, after, sizeof(after));
    x86_bind(&stub, to_original);
    x86_bytes(&stub, prologue, sizeof(prologue));
    x86_jmp(&stub, (uint32_t)(hit + SIG_KC_MOVE_INPUT_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_KC_MOVE_INPUT_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

/* row_key(item, key) draws pad icons while our window is up. */
static int hook_row_key(uintptr_t hit) {
    static const uint8_t cmp_gui[] = {0x83, 0x3D};
    static const uint8_t push_args[] = {0xFF, 0x74, 0x24, 0x04, 0x51};
    static const uint8_t after[] = {0x83, 0xC4, 0x08, 0xC2, 0x04, 0x00};
    static const uint8_t prologue[] = {0x83, 0xEC, 0x44, 0x8B, 0x44, 0x24, 0x48};
    uint8_t zero = 0;
    uint8_t *code = code_stub_space(64);
    X86Stub stub;
    size_t to_original;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, cmp_gui, sizeof(cmp_gui));
    x86_u32(&stub, (uint32_t)(uintptr_t)&g_gui);
    x86_bytes(&stub, &zero, 1);
    to_original = x86_jcc_forward(&stub, X86_JE);
    x86_bytes(&stub, push_args, sizeof(push_args));
    x86_call(&stub, (uint32_t)(uintptr_t)row_key);
    x86_bytes(&stub, after, sizeof(after));
    x86_bind(&stub, to_original);
    x86_bytes(&stub, prologue, sizeof(prologue));
    x86_jmp(&stub, (uint32_t)(hit + SIG_KC_ROW_KEY_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_KC_ROW_KEY_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

/* fill_vocations(gui) replaces the sort entries; edi holds the window. */
static int hook_sort_fill(uintptr_t hit) {
    static const uint8_t push_edi[] = {0x57};
    static const uint8_t after[] = {0x83, 0xC4, 0x04, 0x85, 0xC0};
    static const uint8_t xor_esi[] = {0x33, 0xF6};
    uint8_t *code = code_stub_space(48);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 48, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, push_edi, sizeof(push_edi));
    x86_call(&stub, (uint32_t)(uintptr_t)fill_vocations);
    x86_bytes(&stub, after, sizeof(after));
    x86_jcc(&stub, X86_JNE, (uint32_t)(hit + SIG_KC_SORT_FILL_DONE));
    x86_bytes(&stub, xor_esi, sizeof(xor_esi));
    x86_jmp(&stub, (uint32_t)(hit + SIG_KC_SORT_FILL_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_KC_SORT_FILL_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

/* job_changed(job) records the player's vocation before the input manager
 * switches its key set. */
static int hook_set_job(uintptr_t hit) {
    static const uint8_t push_job[] = {0x51, 0xFF, 0x74, 0x24, 0x08};
    static const uint8_t after[] = {0x83, 0xC4, 0x04, 0x59};
    static const uint8_t prologue[] = {0x81, 0xEC, 0x04, 0x01, 0x00, 0x00};
    uintptr_t site = hit + SIG_SET_JOB_HOOK;
    uint8_t *code = code_stub_space(48);
    X86Stub stub;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 48, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, push_job, sizeof(push_job));
    x86_call(&stub, (uint32_t)(uintptr_t)job_changed);
    x86_bytes(&stub, after, sizeof(after));
    x86_bytes(&stub, prologue, sizeof(prologue));
    x86_jmp(&stub, (uint32_t)(site + SIG_SET_JOB_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(site, SIG_SET_JOB_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

/* sub_menu_done(gui) takes the row pop-up's choice for our window and skips
 * the client's own key data; ebp holds the window. */
static int hook_sub_menu_done(uintptr_t hit) {
    static const uint8_t cmp_ebp[] = {0x3B, 0x2D};
    static const uint8_t push_ebp[] = {0x55};
    static const uint8_t pop_arg[] = {0x83, 0xC4, 0x04};
    static const uint8_t mov_ecx_ebp[] = {0x8B, 0xCD};
    uintptr_t site = hit + SIG_KC_SUB_MENU_DONE_HOOK;
    uintptr_t exit = hit + SIG_KC_SUB_MENU_DONE_EXIT;
    uint32_t original = call_target(hit, SIG_KC_SUB_MENU_DONE_CALL);
    uint8_t *code;
    X86Stub stub;
    size_t to_original;
    if (!code_readable(exit, 10) || code_find((const uint8_t *)exit, 10, SIG_KC_SUB_MENU_DONE_EXIT_BYTES, 0) != 0) {
        return 0;
    }
    code = code_stub_space(64);
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, cmp_ebp, sizeof(cmp_ebp));
    x86_u32(&stub, (uint32_t)(uintptr_t)&g_gui);
    to_original = x86_jcc_forward(&stub, X86_JNE);
    x86_bytes(&stub, push_ebp, sizeof(push_ebp));
    x86_call(&stub, (uint32_t)(uintptr_t)sub_menu_done);
    x86_bytes(&stub, pop_arg, sizeof(pop_arg));
    x86_jmp(&stub, (uint32_t)exit);
    x86_bind(&stub, to_original);
    x86_bytes(&stub, mov_ecx_ebp, sizeof(mov_ecx_ebp));
    x86_call(&stub, original);
    x86_jmp(&stub, (uint32_t)(site + SIG_KC_SUB_MENU_DONE_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(site, SIG_KC_SUB_MENU_DONE_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

/* idle_frame(window) runs on each idle frame of our window; when it closes
 * the window the state's own call, which may unlock it, is skipped. */
static int hook_idle(uintptr_t hit) {
    static const uint8_t cmp_ebp[] = {0x3B, 0x2D};
    static const uint8_t push_ebp[] = {0x55};
    static const uint8_t after[] = {0x83, 0xC4, 0x04, 0x85, 0xC0};
    static const uint8_t original_head[] = {0x55, 0x8B, 0xCB};
    uint32_t original = call_target(hit, SIG_KC_IDLE_CALL);
    uint8_t *code = code_stub_space(64);
    X86Stub stub;
    size_t other_window;
    size_t still_open;
    if (!code) {
        return 0;
    }
    x86_init(&stub, code, 64, (uint32_t)(uintptr_t)code);
    x86_bytes(&stub, cmp_ebp, sizeof(cmp_ebp));
    x86_u32(&stub, (uint32_t)(uintptr_t)&g_gui);
    other_window = x86_jcc_forward(&stub, X86_JNE);
    x86_bytes(&stub, push_ebp, sizeof(push_ebp));
    x86_call(&stub, (uint32_t)(uintptr_t)idle_frame);
    x86_bytes(&stub, after, sizeof(after));
    still_open = x86_jcc_forward(&stub, X86_JE);
    x86_jmp(&stub, (uint32_t)(hit + SIG_KC_IDLE_HOOK_LEN));
    x86_bind(&stub, other_window);
    x86_bind(&stub, still_open);
    x86_bytes(&stub, original_head, sizeof(original_head));
    x86_call(&stub, original);
    x86_jmp(&stub, (uint32_t)(hit + SIG_KC_IDLE_HOOK_LEN));
    return code_finish_stub(&stub) && code_patch_jmp(hit, SIG_KC_IDLE_HOOK_LEN, (uint32_t)(uintptr_t)code);
}

static void install_close(void) {
    uintptr_t check = 0;
    uintptr_t idle = 0;
    if (!find_one("key config close check", SIG_KC_CLOSE_CHECK, &check)) {
        log_text("button config: closing goes through the client's apply prompt");
        return;
    }
    g_close_ready = 1;
    if (!find_one("key config idle", SIG_KC_IDLE, &idle) || !hook_idle(idle)) {
        log_text("button config: Y does not close the window on this client");
    }
}

static void install_sub_menu(void) {
    uintptr_t open = 0;
    uintptr_t done = 0;
    if (!find_one("key config row menu", SIG_KC_SUB_MENU, &open) ||
        !find_one("key config row menu choice", SIG_KC_SUB_MENU_DONE, &done)) {
        log_text("button config: the row menu button resets the row instead");
        return;
    }
    g_popup_root = *(const uint32_t *)(open + SIG_KC_SUB_MENU_GLOBAL);
    g_popup_offset = *(const uint32_t *)(open + SIG_KC_SUB_MENU_POPUP);
    g_popup_reset = (PopupResetFn)(uintptr_t)call_target(open, SIG_KC_SUB_MENU_RESET);
    g_popup_open = (PopupOpenFn)(uintptr_t)call_target(open, SIG_KC_SUB_MENU_OPEN);
    g_gui_lock = (GuiLockFn)(uintptr_t)call_target(open, SIG_KC_SUB_MENU_LOCK);
    g_menu_state_disp = (int8_t)*(const uint8_t *)(open + SIG_KC_SUB_MENU_STATE_DISP);
    g_menu_state_popup = *(const uint32_t *)(open + SIG_KC_SUB_MENU_STATE);
    if (!hook_sub_menu_done(done)) {
        log_text("button config: could not hook the row menu, the row menu button resets the row instead");
        return;
    }
    g_sub_menu_ready = 1;
}

/* The player's current action while High Scepter, or -1. The human comes from
 * the pad state the pad update is reading keys for, and counts only when it
 * points back at the ready player's job byte. */
static int32_t high_scepter_action(uint32_t pad_state) {
    uint32_t data;
    uint32_t human;
    if (pad_runtime_job() != JOB_HIGH_SCEPTER || !g_player_action || !g_human_job || !g_data_job) {
        return -1;
    }
    data = ready_player();
    if (!data || !code_readable(pad_state + PAD_STATE_HUMAN, 4)) {
        return -1;
    }
    human = *(volatile uint32_t *)(uintptr_t)(pad_state + PAD_STATE_HUMAN);
    if (!human || !code_readable(human + g_human_job, 4) ||
        *(volatile uint32_t *)(uintptr_t)(human + g_human_job) != data + g_data_job) {
        return -1;
    }
    return g_player_action(human);
}

static int job_get_opening(const uint8_t *code) {
    static const uint8_t load[] = {0x8B, 0x4C, 0x24, 0x04, 0x85, 0xC9, 0x74};
    static const uint8_t add[] = {0x81, 0xC1};
    return code_readable((uintptr_t)code, JOB_GET_OFFSET + 4) && memcmp(code, load, sizeof(load)) == 0 &&
           memcmp(code + sizeof(load) + 1, add, sizeof(add)) == 0;
}

static void install_ruin_blade_check(void) {
    uintptr_t hit = 0;
    uintptr_t pad = 0;
    const uint8_t *job_get = (const uint8_t *)(uintptr_t)g_player_job;
    if (!find_one("Ruin Blade aim", SIG_PLAYER_ACTION, &hit) || !find_one("pad human", SIG_PAD_HUMAN, &pad) ||
        !job_get_opening(job_get)) {
        log_text("button config: Ruin Blade fires only from the Grab button while aiming");
        return;
    }
    g_player_action = (PlayerActionFn)(uintptr_t)call_target(hit, SIG_PLAYER_ACTION_CALL);
    g_human_job = *(const uint32_t *)(pad + SIG_PAD_HUMAN_JOB);
    g_data_job = *(const uint32_t *)(job_get + JOB_GET_OFFSET);
    inputhook_set_ruin_blade_check(high_scepter_action);
    log_text("button config: Ruin Blade fires from its own buttons while aiming");
}

static void install_job_poll(void) {
    uintptr_t hit = 0;
    if (!find_one("player job", SIG_PLAYER_JOB, &hit)) {
        log_text("button config: the vocation is known after a job change or System Config closes");
        return;
    }
    g_player_root = *(const uint32_t *)(hit + SIG_PLAYER_JOB_MANAGER);
    g_player = (PlayerFn)(uintptr_t)call_target(hit, SIG_PLAYER_JOB_PLAYER);
    g_player_job = (PlayerJobFn)(uintptr_t)call_target(hit, SIG_PLAYER_JOB_GET);
    pad_runtime_set_poll_hook(poll_job);
    gamehook_follow_input_manager(*(const uint32_t *)(hit + SIG_PLAYER_JOB_INPUT));
    log_text("button config: reading the player's vocation and key sets");
    install_ruin_blade_check();
}

void buttonconfig_install(void (*log)(const char *line)) {
    uintptr_t show = 0;
    uintptr_t move = 0;
    uintptr_t undo = 0;
    uintptr_t row = 0;
    uintptr_t text = 0;
    uintptr_t fill = 0;
    uintptr_t refresh = 0;
    uintptr_t job = 0;
    uintptr_t by_key = 0;
    uintptr_t release = 0;
    char line[160];
    g_log = log;
    if (g_ready) {
        return;
    }
    g_categories.vtable = k_category_vtable;
    g_keys.vtable = k_key_vtable;
    g_handler.vtable = k_handler_vtable;

    if (find_one("input manager vocation", SIG_SET_JOB, &job) && hook_set_job(job)) {
        log_text("button config: following the player's vocation");
    }
    install_job_poll();
    if (!find_one("key config show", SIG_KC_SHOW, &show) || !find_one("key config input", SIG_KC_MOVE_INPUT, &move) ||
        !find_one("key config undo", SIG_KC_UNDO_PUSH, &undo) || !find_one("key config row", SIG_KC_ROW_KEY, &row) ||
        !find_one("key config row text", SIG_KC_ROW_TEXT, &text) ||
        !find_one("key config sort list", SIG_KC_SORT_FILL, &fill)) {
        log_text("button config: Customize is unavailable on this client");
        return;
    }
    if (find_one("key config refresh", SIG_KC_REFRESH_KEYS, &refresh)) {
        g_refresh_keys = (GuiObjectFn)(uintptr_t)refresh;
    }
    if (find_one("message key lookup", SIG_MESSAGE_BY_KEY, &by_key)) {
        g_message_index = (MessageIndexFn)(uintptr_t)call_target(by_key, SIG_MESSAGE_BY_KEY_INDEX);
    }
    if (find_one("list slot release", SIG_LIST_RELEASE_SLOTS, &release)) {
        g_release_slots = (ListReleaseFn)release;
    }
    g_is_showable = (GuiTestFn)(uintptr_t)call_target(show, SIG_KC_SHOW_IS_SHOWABLE);
    g_set_categories = (GuiObjectFn)(uintptr_t)call_target(show, SIG_KC_SHOW_SET_CATEGORIES);
    g_set_keys = (GuiObjectFn)(uintptr_t)call_target(show, SIG_KC_SHOW_SET_KEYS);
    g_set_handler = (GuiObjectFn)(uintptr_t)call_target(show, SIG_KC_SHOW_SET_HANDLER);
    g_show = (GuiShowFn)(uintptr_t)call_target(show, SIG_KC_SHOW_SHOW);
    g_set_mode = (SetModeFn)(uintptr_t)call_target(move, SIG_KC_MOVE_INPUT_SET_MODE);
    g_list_set_key = (ListSetKeyFn)(uintptr_t)call_target(move, SIG_KC_MOVE_INPUT_SET_KEY);
    g_undo_push = (UndoPushFn)(uintptr_t)call_target(undo, SIG_KC_UNDO_PUSH_CALL);
    g_set_text = (SetTextFn)(uintptr_t)call_target(text, SIG_KC_ROW_TEXT_CALL);
    g_add_message = (AddMessageFn)(uintptr_t)call_target(fill, SIG_KC_SORT_FILL_ADD);
    g_set_visible = (SetVisibleFn)(uintptr_t)call_target(fill, SIG_KC_SORT_FILL_VISIBLE);
    g_pulldown_disp = *(const uint32_t *)(fill + SIG_KC_SORT_FILL_PULLDOWN);

    if (!hook_sort_fill(fill) || !hook_row_key(row) || !hook_move_input(move) || !hook_show(show)) {
        log_text("button config: could not hook the Key Config window");
        return;
    }
    install_sub_menu();
    install_close();
    g_ready = 1;
    snprintf(line, sizeof(line), "button config: Key Config window hooked (show=%08lX input=%08lX row=%08lX)",
             (unsigned long)show, (unsigned long)move, (unsigned long)row);
    log_text(line);
}
