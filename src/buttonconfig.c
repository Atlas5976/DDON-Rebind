#include "buttonconfig.h"

#include "capture.h"
#include "codepatch.h"
#include "codesig.h"
#include "gamehook.h"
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
#define KC_MESSAGE_MODIFIER_NOTE 11u
#define KC_MESSAGE_PRESS_KEY 12u
#define KC_MESSAGE_BLANK_KEYS 14u
#define KC_TITLE_KEY "kc_title_en"
#define VOCATION_ROWS_SHOWN 6u

#define CAT_JOB 1
#define CAT_OPTIONS PAD_TAB_OPTIONS
#define CAT_COUNT PAD_TAB_COUNT

#define KEY_DEFAULT 0xFFFFu
#define KEY_OPTION_OFF 0xFFFEu
#define KEY_OPTION_ON 0xFFFDu
#define CAPTURE_IDLE_MS 300u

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
    EDIT_UNDO
};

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
static uint32_t g_pulldown_disp;

static volatile uint8_t g_pending;
static volatile uint32_t g_gui;
static uint32_t g_menu;
static int g_voc;
static PadConfig g_view;
static UndoRecord g_undo[CAT_COUNT];
static PadCapture g_capture;
static uint32_t g_capture_gui;
static DWORD g_capture_seen;
static uint32_t g_kc_gmd;
static uint32_t g_other_gmd[8];
static unsigned g_other_next;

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

static uint16_t action_code(int action) {
    PadBind shipped;
    PadBind effective;
    const PadBind *bind = &g_view.bind[action];
    int have = gamehook_default_bind(action, &shipped);
    if (!have) {
        have = pad_action_fallback(action, &shipped) && !pad_chord_is_keep(shipped.chord[0]);
    }
    if (pad_effective_bind(&g_view, action, have ? shipped.chord[0].buttons : 0, &effective)) {
        return pad_chord_is_keep(effective.chord[0]) ? KEY_DEFAULT : effective.chord[0].buttons;
    }
    if (pad_chord_is_keep(bind->chord[0])) {
        return have ? shipped.chord[0].buttons : KEY_DEFAULT;
    }
    return bind->chord[0].buttons;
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
    if (code == 0) {
        lstrcpynA(out, "<ICON KB_BLANK>", (int)size);
        return;
    }
    if (code == KEY_DEFAULT) {
        lstrcpynA(out, "Default", (int)size);
        return;
    }
    if (code == KEY_OPTION_ON || code == KEY_OPTION_OFF) {
        lstrcpynA(out, code == KEY_OPTION_ON ? "On" : "Off", (int)size);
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
    int action;
    if (cat == CAT_OPTIONS) {
        return pad_option_label(row);
    }
    action = row_action(cat, row);
    if (action < 0) {
        return "";
    }
    if (cat == CAT_JOB) {
        if (g_voc > 0) {
            return pad_voc_action_label(g_voc, action);
        }
        pad_voc_combined_label(action, 1, text, (int)sizeof(text));
        return text;
    }
    return pad_action_label(action);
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

static void refresh_rows(uint32_t gui) {
    reload_view();
    if (g_refresh_keys) {
        g_refresh_keys(gui, &g_keys);
    } else {
        g_set_keys(gui, &g_keys);
    }
}

static void rebuild_rows(uint32_t gui) {
    reload_view();
    g_set_keys(gui, &g_keys);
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
    } else if ((kind == EDIT_SET || kind == EDIT_RESET) && pad_runtime_copy_config(&stored)) {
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

static void THISCALL on_close(NativeObject *self, uint32_t gui) {
    uint32_t handler = g_menu + KC_MENU_HANDLER;
    (void)self;
    g_pending = 0;
    if (g_menu) {
        uint32_t close = code_read_u32(code_read_u32(handler) + 4);
        if (code_executable(close)) {
            ((OnCloseFn)(uintptr_t)close)(handler, gui);
        }
    }
    g_gui = 0;
    log_text("button config: window closed");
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
    (void)self;
    g_voc = index <= PAD_VOC_COUNT ? (int)index : 0;
    memset(g_undo, 0, sizeof(g_undo));
    snprintf(line, sizeof(line), "button config: showing %s", pad_voc_name(g_voc));
    log_text(line);
    rebuild_rows(gui);
}

static void THISCALL on_key_sub_menu(NativeObject *self, uint32_t gui, uint32_t cat, uint32_t row) {
    (void)self;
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
    reload_view();
    g_set_categories(gui, &g_categories);
    g_set_keys(gui, &g_keys);
    g_set_handler(gui, &g_handler);
    g_show(gui);
    log_text("button config: window open");
    return 1;
}

static void finish_input(uint32_t gui, int cat, uint32_t row, uint32_t original, int kind, uint16_t code) {
    uint32_t slot = (uint32_t)cat < KC_UNDO_CATEGORIES ? (uint32_t)cat : 0;
    if (run_edit(kind, cat, (int)row, code)) {
        reload_view();
        g_undo_push(gui + (KC_UNDO_SLOTS + slot) * KC_UNDO_SLOT_BYTES, original, row);
    }
    g_list_set_key(gui + KC_KEY_LIST, row, row_code(cat, (int)row));
    g_set_mode(gui, KC_MODE_LIST);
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

static int is_key_config_messages(uint32_t gmd) {
    unsigned i;
    if (!gmd) {
        return 0;
    }
    if (gmd == g_kc_gmd) {
        return 1;
    }
    for (i = 0; i < sizeof(g_other_gmd) / sizeof(g_other_gmd[0]); i++) {
        if (g_other_gmd[i] == gmd) {
            return 0;
        }
    }
    if (g_message_index && g_message_index(gmd, KC_TITLE_KEY) >= 0) {
        g_kc_gmd = gmd;
        return 1;
    }
    g_other_gmd[g_other_next++ % (sizeof(g_other_gmd) / sizeof(g_other_gmd[0]))] = gmd;
    return 0;
}

const char *buttonconfig_message(uint32_t gmd, uint32_t index) {
    const char *text = NULL;
    if (!g_pending && !g_gui) {
        return NULL;
    }
    switch (index) {
    case KC_MESSAGE_TITLE:
    case KC_MESSAGE_TITLE_JP:
        text = "Button Config";
        break;
    case KC_MESSAGE_DEFAULT_KEYS:
        text = "Default Buttons";
        break;
    case KC_MESSAGE_FIXED_KEY:
        text = "This button can't be changed";
        break;
    case KC_MESSAGE_MODIFIER_NOTE:
        text = "Hold a shoulder button, trigger or stick button with another button to bind a combination.";
        break;
    case KC_MESSAGE_PRESS_KEY:
        text = "Press the button or combination to set. Esc cancels, Delete clears.";
        break;
    case KC_MESSAGE_BLANK_KEYS:
        text = "Blank Buttons";
        break;
    default:
        return NULL;
    }
    return is_key_config_messages(gmd) ? text : NULL;
}

int buttonconfig_begin(void) {
    if (!g_ready) {
        return 0;
    }
    g_gui = 0;
    g_kc_gmd = 0;
    memset(g_other_gmd, 0, sizeof(g_other_gmd));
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
    if (!find_one("key config show", SIG_KC_SHOW, &show) || !find_one("key config input", SIG_KC_MOVE_INPUT, &move) ||
        !find_one("key config undo", SIG_KC_UNDO_PUSH, &undo) || !find_one("key config row", SIG_KC_ROW_KEY, &row) ||
        !find_one("key config row text", SIG_KC_ROW_TEXT, &text) ||
        !find_one("key config sort list", SIG_KC_SORT_FILL, &fill)) {
        log_text("button config: Customize opens the controller overlay instead");
        return;
    }
    if (find_one("key config refresh", SIG_KC_REFRESH_KEYS, &refresh)) {
        g_refresh_keys = (GuiObjectFn)(uintptr_t)refresh;
    }
    if (find_one("message key lookup", SIG_MESSAGE_BY_KEY, &by_key)) {
        g_message_index = (MessageIndexFn)(uintptr_t)call_target(by_key, SIG_MESSAGE_BY_KEY_INDEX);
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
    g_ready = 1;
    snprintf(line, sizeof(line), "button config: Key Config window hooked (show=%08lX input=%08lX row=%08lX)",
             (unsigned long)show, (unsigned long)move, (unsigned long)row);
    log_text(line);
}
