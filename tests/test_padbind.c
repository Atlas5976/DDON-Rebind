#include "../src/capture.h"
#include "../src/codesig.h"
#include "../src/config.h"
#include "../src/inputsplit.h"
#include "../src/keytable.h"
#include "../src/padbind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fails;

static void expect(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        g_fails++;
    }
}

typedef struct FakeMem {
    unsigned char *bytes;
    size_t size;
} FakeMem;

static int fake_read(void *ctx, uintptr_t addr, void *dst, size_t size) {
    FakeMem *mem = (FakeMem *)ctx;
    if (addr + size < addr || addr + size > mem->size) {
        return 0;
    }
    memcpy(dst, mem->bytes + addr, size);
    return 1;
}

static uintptr_t g_write_addrs[8];
static int g_write_count;

static int fake_write(void *ctx, uintptr_t addr, const void *src, size_t size) {
    FakeMem *mem = (FakeMem *)ctx;
    if (addr + size < addr || addr + size > mem->size) {
        return 0;
    }
    if (g_write_count < (int)(sizeof(g_write_addrs) / sizeof(g_write_addrs[0]))) {
        g_write_addrs[g_write_count++] = addr;
    }
    memcpy(mem->bytes + addr, src, size);
    return 1;
}

static void put_u32(unsigned char *bytes, size_t addr, uint32_t value) {
    memcpy(bytes + addr, &value, 4);
}

static void put_u16(unsigned char *bytes, size_t addr, uint16_t value) {
    memcpy(bytes + addr, &value, 2);
}

static uint32_t get_u32(unsigned char *bytes, size_t addr) {
    uint32_t value;
    memcpy(&value, bytes + addr, 4);
    return value;
}

static uint16_t get_u16(unsigned char *bytes, size_t addr) {
    uint16_t value;
    memcpy(&value, bytes + addr, 2);
    return value;
}

int main(void) {
    PadConfig cfg;
    PadState state;
    PadChord chord;
    PadBind bind;
    char text[64];

    pad_config_defaults(&cfg);
    expect(cfg.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A), "jump defaults to A");
    expect(cfg.bind[ACT_CONFIRM].chord[0].buttons == pad_button_bit(BTN_A), "confirm defaults to A");
    expect(cfg.bind[ACT_CANCEL].chord[0].buttons == pad_button_bit(BTN_B), "cancel defaults to B");
    expect(pad_chord_is_keep(cfg.bind[ACT_CUSTOM1].chord[0]), "custom skills start on the game default");
    expect(pad_action_kb(ACT_INTERACT) == 0x02 && pad_action_kb_count(ACT_INTERACT) == 1,
           "interact writes the field touch slot");
    expect(pad_action_kb_count(ACT_GRAB) == 0 && pad_action_pad_btn(ACT_GRAB) == 0x24,
           "grab writes the lift prompt and no key-custom slot");
    expect(pad_action_kb(ACT_MINIMAP) == 0x69 && pad_action_kb(ACT_MINIMAP_SCALE) == 0x6A,
           "mini-map actions use the client mini-map slots");
    expect(pad_action_from_key("Grab") == ACT_GRAB, "Grab stays its own action");
    expect(pad_action_from_key("DirectChat") < 0 && pad_action_from_key("ShortcutMap") < 0 &&
               pad_action_from_key("MapZoomIn") < 0,
           "menu rows the controller cannot use are gone");
    expect(pad_action_from_key("Multi1") < 0 && pad_action_from_key("Multi12") < 0 &&
               pad_action_kb(ACT_MULTI) == 0x37,
           "keyboard shortcut slots are gone and the controller multi shortcut stays");
    expect(strcmp(pad_tab_label(pad_action_tab(ACT_CHAT)), "Tools") == 0, "chat stays on the Tools tab");
    expect(pad_tab_action_count(0) + pad_tab_action_count(1) + pad_tab_action_count(2) + pad_tab_action_count(3) ==
               PAD_ACT_COUNT,
           "every action belongs to one tab");
    expect(pad_tab_count() == 5 && strcmp(pad_tab_label(PAD_TAB_OPTIONS), "Options") == 0 &&
               pad_tab_action_count(PAD_TAB_OPTIONS) == 0,
           "the Options tab holds options instead of actions");
    expect(cfg.palette_chords == 1 && pad_option_get(&cfg, OPT_PALETTE_CHORDS) == 1 &&
               strcmp(pad_option_key(OPT_PALETTE_CHORDS), "PaletteChords") == 0 &&
               pad_option_hint(OPT_PALETTE_CHORDS)[0] != 0,
           "palette chords for custom skills start on");
    expect(cfg.hide_trigger_icons == 1 && pad_option_get(&cfg, OPT_HIDE_TRIGGER_ICONS) == 1 &&
               strcmp(pad_option_key(OPT_HIDE_TRIGGER_ICONS), "HideTriggerIcons") == 0 &&
               pad_option_default(OPT_HIDE_TRIGGER_ICONS) == 1,
           "trigger shortcut icons start hidden");
    {
        /* Bytes from the PC client's uGUIActionPalette guide update. */
        static const uint8_t code[] = {0x90, 0x90, 0xA1, 0xA0, 0x44, 0x20, 0x02, 0x8B, 0x8F, 0x20, 0x0A, 0x00,
                                       0x00, 0x80, 0xB8, 0xD7, 0x4A, 0x00, 0x00, 0x00, 0x74, 0x1E, 0x85, 0xC9,
                                       0x74, 0x07, 0x6A, 0x00, 0xE8, 0x04, 0xD5, 0x85, 0x00};
        static const uint8_t pad_ext[] = {0x8B, 0x0D, 0xB4, 0x45, 0x20, 0x02, 0x8D, 0x89, 0x78, 0x10, 0x00, 0x00,
                                          0xE8, 0x8B, 0x0D, 0xB4, 0x45, 0x20, 0x02, 0x8D, 0x89, 0x78, 0x10, 0x00,
                                          0x00, 0xE8};
        size_t at = 0;
        expect(code_find_unique(code, sizeof(code), SIG_TRIGGER_ICONS, &at) && at == 2 &&
                   code[at + SIG_TRIGGER_ICONS_BRANCH] == TRIGGER_ICONS_SHOW,
               "the trigger icon signature lands on the palette-held branch");
        expect(code_find(code, sizeof(code) - 8, SIG_TRIGGER_ICONS, 0) < 0, "a cut-off signature does not match");
        expect(code_find(pad_ext, sizeof(pad_ext), SIG_PAD_EXT, 0) == 0 &&
                   code_find(pad_ext, sizeof(pad_ext), SIG_PAD_EXT, 1) == 13 &&
                   !code_find_unique(pad_ext, sizeof(pad_ext), SIG_PAD_EXT, NULL),
               "repeated signatures are found in order and are not unique");
        expect(code_find(code, sizeof(code), "GG 00", 0) < 0 && code_find(code, sizeof(code), "?? 90", 0) < 0,
               "malformed and leading-wildcard patterns match nothing");
    }
    {
        PadConfig chords;
        PadBind effective;
        pad_config_defaults(&chords);
        expect(pad_palette_action(ACT_CUSTOM1) == ACT_GUARD && pad_palette_action(ACT_CUSTOM2) == ACT_GUARD &&
                   pad_palette_action(ACT_CUSTOM3) == ACT_ATTRACT && pad_palette_action(ACT_CUSTOM4) == ACT_ATTRACT &&
                   pad_palette_action(ACT_JUMP) < 0,
               "custom skills 1-2 follow the left palette and 3-4 follow the right palette");
        expect(!pad_effective_bind(&chords, ACT_CUSTOM1, pad_button_bit(BTN_X), &effective),
               "default skills with default palettes stay on the game's own entries");
        pad_bind_parse("X", &chords.bind[ACT_CUSTOM1]);
        pad_bind_parse("Y", &chords.bind[ACT_CUSTOM3]);
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_LB) | pad_button_bit(BTN_X)),
               "custom skill 1 on X becomes LB+X");
        expect(pad_effective_bind(&chords, ACT_CUSTOM3, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_RB) | pad_button_bit(BTN_Y)),
               "custom skill 3 on Y becomes RB+Y");
        pad_bind_parse("LT", &chords.bind[ACT_GUARD]);
        pad_bind_parse("RB+X", &chords.bind[ACT_CUSTOM1]);
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_LT) | pad_button_bit(BTN_X)),
               "the left palette bind replaces the modifiers recorded on custom skill 1");
        pad_effective_format(&chords, ACT_CUSTOM1, text, (int)sizeof(text));
        expect(strcmp(text, "LT+X") == 0, "the menu shows the chord the game will use");
        chords.bind[ACT_CUSTOM2].chord[0].buttons = PAD_CHORD_DEFAULT;
        expect(pad_effective_bind(&chords, ACT_CUSTOM2, pad_button_bit(BTN_Y), &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_LT) | pad_button_bit(BTN_Y)),
               "a default custom skill keeps its own button and follows a moved palette");
        pad_effective_format(&chords, ACT_CUSTOM2, text, (int)sizeof(text));
        expect(strcmp(text, "LT+Default") == 0, "a default custom skill shows the palette it follows");
        chords.bind[ACT_CUSTOM4].chord[0].buttons = 0;
        expect(pad_effective_bind(&chords, ACT_CUSTOM4, 0, &effective) && effective.chord[0].buttons == 0,
               "an unbound custom skill stays unbound");
        pad_bind_parse("A", &chords.bind[ACT_GUARD]);
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_RB) | pad_button_bit(BTN_X)),
               "a palette on a face button leaves the custom skill bind as recorded");
        pad_bind_parse("LT", &chords.bind[ACT_GUARD]);
        chords.palette_chords = 0;
        expect(pad_effective_bind(&chords, ACT_CUSTOM1, 0, &effective) &&
                   effective.chord[0].buttons == (pad_button_bit(BTN_RB) | pad_button_bit(BTN_X)),
               "with the option off custom skills use their binds as recorded");
        expect(!pad_effective_bind(&chords, ACT_CUSTOM2, pad_button_bit(BTN_Y), &effective),
               "with the option off default custom skills stay on the game's own entries");
    }
    {
        int action;
        int hints_ok = 1;
        for (action = 0; action < PAD_ACT_COUNT; action++) {
            const char *hint = pad_action_hint(action);
            const char *dot = hint ? strchr(hint, '.') : NULL;
            if (action >= ACT_GUARD && action <= ACT_KEEN_SIGHT) {
                if (!hint || !hint[0] || !strchr(hint, ':')) {
                    hints_ok = 0;
                }
                continue;
            }
            if (!hint || !hint[0] || !dot || dot[1] != 0 || strchr(dot + 1, '.')) {
                hints_ok = 0;
            }
        }
        expect(hints_ok, "every action has a tooltip");
        expect(strcmp(pad_action_label(ACT_GUARD), "Left Palette") == 0 &&
                   strcmp(pad_action_label(ACT_ATTRACT), "Right Palette") == 0 &&
                   strcmp(pad_action_label(ACT_KEEN_SIGHT), "Job action 16") == 0,
               "job tab rows use generic job action names");
        expect(strncmp(pad_action_hint(ACT_GUARD), "Hold this to show the left custom-skill palette.\n", 49) == 0 &&
                   strncmp(pad_action_hint(ACT_ATTRACT), "Hold this to show the right custom-skill palette.\n", 50) == 0,
               "palette modifiers stay at the top of the shared job action tooltips");
        expect(cfg.bind[ACT_GUARD].chord[0].buttons == pad_button_bit(BTN_LB) &&
                   cfg.bind[ACT_ATTRACT].chord[0].buttons == pad_button_bit(BTN_RB),
               "left and right palette modifiers default to LB and RB");
        expect(strstr(pad_action_hint(ACT_GUARD), "Fighter: Guard") != NULL &&
                   strstr(pad_action_hint(ACT_GUARD), "Seeker: Rope Stance") != NULL &&
                   strstr(pad_action_hint(ACT_GUARD), "Hunter:") == NULL,
               "job action tooltips list only the vocations that use that row");
        expect(strstr(pad_action_hint(ACT_JOB2), "Spirit Lancer: Attack Boost") != NULL &&
                   strstr(pad_action_hint(ACT_LOCKON), "High Scepter: Lock-on") != NULL,
               "job action tooltips name the vocation action on that row");
        expect(strstr(pad_action_hint(ACT_ELIXIR), "Spirit Lancer") == NULL,
               "the controller reads Attack Boost from Job action 5, so Job action 9 is Alchemist only");
        expect(pad_action_hint(ACT_GRAB)[0] != 0 && strstr(pad_action_hint(ACT_MULTI), "shortcut palette") != NULL,
               "grab and multi shortcut tooltips describe those actions");
    }
    expect(pad_chord_parse("Keep", &chord) && pad_chord_is_keep(chord), "older Keep entries still load");
    pad_chord_format(chord, text, (int)sizeof(text));
    expect(strcmp(text, "Default") == 0, "Keep is shown as Default");

    memset(&state, 0, sizeof(state));
    state.buttons = 0x1000;
    expect(pad_bind_down(&cfg.bind[ACT_JUMP], &state, 30), "A fires jump");
    expect(pad_bind_down(&cfg.bind[ACT_CONFIRM], &state, 30), "A also fires confirm");
    expect(!pad_bind_down(&cfg.bind[ACT_CANCEL], &state, 30), "A does not fire cancel");

    expect(pad_chord_parse("LB+X", &chord), "parse LB+X");
    pad_chord_format(chord, text, (int)sizeof(text));
    expect(strcmp(text, "LB+X") == 0, "format LB+X");
    memset(&state, 0, sizeof(state));
    state.buttons = 0x4000;
    expect(!pad_chord_down(chord, &state, 30), "X alone does not fire LB+X");
    state.buttons = 0x4100;
    expect(pad_chord_down(chord, &state, 30), "LB held with X fires the chord");

    {
        PadCapture capture;
        PadChord captured;
        memset(&state, 0, sizeof(state));
        state.buttons = 0x1000;
        pad_capture_start(&capture, 30);
        expect(pad_capture_update(&capture, &state, 1000) == PAD_CAPTURE_WAIT_RELEASE,
               "capture waits for the select press to be released");
        memset(&state, 0, sizeof(state));
        expect(pad_capture_update(&capture, &state, 1100) == PAD_CAPTURE_LISTEN, "capture starts listening after release");
        state.buttons = 0x0100;
        expect(pad_capture_update(&capture, &state, 1400) == PAD_CAPTURE_LISTEN, "holding LB keeps listening");
        state.buttons = 0x4100;
        expect(pad_capture_update(&capture, &state, 1600) == PAD_CAPTURE_DONE,
               "adding X while LB is held confirms the chord at once");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "LB+X") == 0, "held LB and X become the chord LB+X");

        pad_capture_start(&capture, 30);
        memset(&state, 0, sizeof(state));
        pad_capture_update(&capture, &state, 0);
        state.buttons = 0x1000;
        expect(pad_capture_update(&capture, &state, 100) == PAD_CAPTURE_LISTEN, "holding A alone keeps listening");
        memset(&state, 0, sizeof(state));
        expect(pad_capture_update(&capture, &state, 200) == PAD_CAPTURE_DONE, "releasing a single button confirms it");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "A") == 0, "a single press becomes that button");

        pad_capture_start(&capture, 30);
        memset(&state, 0, sizeof(state));
        pad_capture_update(&capture, &state, 0);
        expect(pad_capture_update(&capture, &state, 5000) == PAD_CAPTURE_TIMEOUT,
               "five seconds with no controller input leaves the binding unchanged");

        pad_capture_start(&capture, 30);
        pad_capture_update(&capture, &state, 0);
        state.lt = 200;
        pad_capture_update(&capture, &state, 100);
        state.buttons = 0x1000;
        expect(pad_capture_update(&capture, &state, 200) == PAD_CAPTURE_DONE,
               "pressing A while LT is held confirms at once");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "LT+A") == 0, "held trigger and A become LT+A");
    }

    expect(pad_bind_parse("A|LB+A", &bind), "parse alternate bind");
    pad_bind_format(&bind, text, (int)sizeof(text));
    expect(strcmp(text, "A|LB+A") == 0, "format alternate bind");

    {
        const char *path = "/tmp/ddo_padbind_test.ini";
        PadConfig loaded;
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(pad_config_save(path, &cfg), "config save");
        expect(pad_config_load(path, &loaded), "config load");
        expect(loaded.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A), "saved jump stays A");
        expect(loaded.bind[ACT_CONFIRM].chord[0].buttons == pad_button_bit(BTN_A), "saved confirm stays A");
        expect(loaded.bind[ACT_CUSTOM1].chord[0].buttons == cfg.bind[ACT_CUSTOM1].chord[0].buttons,
               "saved custom-skill chord reloads");
        expect(loaded.palette_chords == 1, "palette chords save on by default");
        cfg.palette_chords = 0;
        expect(pad_config_save(path, &cfg) && pad_config_load(path, &loaded) && loaded.palette_chords == 0,
               "palette chords can be saved off");
        expect(loaded.hide_trigger_icons == 1, "hidden trigger icons save by default");
        cfg.hide_trigger_icons = 0;
        expect(pad_config_save(path, &cfg) && pad_config_load(path, &loaded) && loaded.hide_trigger_icons == 0,
               "trigger icons can be saved shown");
    }

    {
        enum { PTRS = 0x100, OBJS = 0x400 };
        size_t size = OBJS + KEY_TABLE_LEN * KEY_OBJECT_SIZE;
        FakeMem fake;
        KeyMem mem;
        KeyLayout layout = {5, 12, 16, 20, 44};
        KeyMasks masks;
        KeyEntrySnap original[KEY_TABLE_LEN];
        int index;
        fake.bytes = (unsigned char *)calloc(1, size);
        fake.size = size;
        mem.read = fake_read;
        mem.write = fake_write;
        mem.ctx = &fake;
        for (index = 0; index < KEY_TABLE_LEN; index++) {
            size_t object = OBJS + (size_t)index * KEY_OBJECT_SIZE;
            put_u32(fake.bytes, PTRS + (size_t)index * 4, (uint32_t)object);
            fake.bytes[object + 5] = (unsigned char)index;
            put_u16(fake.bytes, object + 12, 1);
            put_u32(fake.bytes, object + 20, 0);
        }
        put_u32(fake.bytes, OBJS + 0x01 * KEY_OBJECT_SIZE + 16, 0x1000); /* jump A */
        put_u32(fake.bytes, OBJS + 0x3B * KEY_OBJECT_SIZE + 16, 0x1000); /* cancel A */
        put_u32(fake.bytes, OBJS + 0x3C * KEY_OBJECT_SIZE + 16, 0x2000); /* confirm B */
        put_u32(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 16, 0x2000); /* interact B */
        put_u32(fake.bytes, OBJS + 0x3E * KEY_OBJECT_SIZE + 16, 0x4000); /* UI X */
        put_u32(fake.bytes, OBJS + 0x3F * KEY_OBJECT_SIZE + 16, 0x8000); /* UI Y */
        put_u32(fake.bytes, OBJS + 0x40 * KEY_OBJECT_SIZE + 16, 0x0100); /* LB */
        put_u32(fake.bytes, OBJS + 0x41 * KEY_OBJECT_SIZE + 16, 0x0200); /* RB */
        put_u32(fake.bytes, OBJS + 0x42 * KEY_OBJECT_SIZE + 16, 0x0400); /* LT */
        put_u32(fake.bytes, OBJS + 0x43 * KEY_OBJECT_SIZE + 16, 0x0800); /* RT */
        put_u32(fake.bytes, OBJS + 0x3D * KEY_OBJECT_SIZE + 16, 0x0010); /* start */
        put_u32(fake.bytes, OBJS + 0x50 * KEY_OBJECT_SIZE + 16, 0x0020); /* back */
        put_u32(fake.bytes, OBJS + 0x7E * KEY_OBJECT_SIZE + 16, 0x2000); /* grab item B */
        put_u32(fake.bytes, OBJS + 0x50 * KEY_OBJECT_SIZE + 16, 0x0020); /* select back */

        expect(key_table_valid(&mem, PTRS, &layout), "fabricated key table validates");
        fake.bytes[OBJS + 5 * KEY_OBJECT_SIZE + 5] = 9;
        expect(!key_table_valid(&mem, PTRS, &layout), "mismatched action index is rejected");
        fake.bytes[OBJS + 5 * KEY_OBJECT_SIZE + 5] = 5;
        fake.bytes[OBJS + 0x13 * KEY_OBJECT_SIZE + 5] = 0;
        fake.bytes[OBJS + 0x15 * KEY_OBJECT_SIZE + 5] = 0;
        expect(key_table_valid(&mem, PTRS, &layout), "unused slots may keep the fallback action index");
        expect(key_table_index_matches(&mem, PTRS, &layout) == KEY_TABLE_LEN - 2,
               "fallback unused slots are not counted as index matches");
        fake.bytes[OBJS + 0x13 * KEY_OBJECT_SIZE + 5] = 0x13;
        fake.bytes[OBJS + 0x15 * KEY_OBJECT_SIZE + 5] = 0x15;

        expect(key_learn_masks(&mem, PTRS, &layout, &masks), "button masks are learned from the live table");
        expect(masks.button[BTN_A] == 0x1000, "A mask learned from jump");
        expect(masks.button[BTN_B] == 0x2000, "B mask learned from confirm");
        expect(masks.modifier_flag[BTN_LB] == 0x0002, "LB chord flag follows the learned LB mask");

        put_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16, 0x4200); /* custom skill 3 RB+X */
        put_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12, 0x0005);
        for (index = 0; index < KEY_TABLE_LEN; index++) {
            uint32_t object = get_u32(fake.bytes, PTRS + (size_t)index * 4);
            key_read_entry(&mem, object, &layout, &original[index]);
        }
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "bindings write into the key table");
        expect(get_u32(fake.bytes, OBJS + 0x01 * KEY_OBJECT_SIZE + 16) == 0x1000, "jump stays on A");
        expect(get_u32(fake.bytes, OBJS + 0x3C * KEY_OBJECT_SIZE + 16) == 0x1000, "confirm moves to A");
        expect(get_u32(fake.bytes, OBJS + 0x3B * KEY_OBJECT_SIZE + 16) == 0x2000, "cancel moves to B");
        expect(get_u32(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 16) == 0x4000, "custom skill uses the X mask");
        expect((get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0002) != 0,
               "custom skill requires the LB modifier");
        expect(get_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16) == 0x4200,
               "default custom skill 3 stays on the game's entry while the right palette is default");
        pad_bind_parse("X", &cfg.bind[ACT_CUSTOM1]);
        pad_bind_parse("LT", &cfg.bind[ACT_GUARD]);
        pad_bind_parse("RT", &cfg.bind[ACT_ATTRACT]);
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette binds write into custom skills");
        expect((get_u32(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 16) & 0x4000) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0008) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0002) == 0,
               "custom skill 1 on X is held with the left palette on LT");
        expect((get_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16) & 0x4000) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12) & 0x0010) != 0 &&
                   (get_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12) & 0x0004) == 0,
               "default custom skill 3 keeps X and follows the right palette to RT");
        cfg.palette_chords = 0;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette chords can be turned off");
        expect(get_u32(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 16) == 0x4200 &&
                   get_u16(fake.bytes, OBJS + 0x0E * KEY_OBJECT_SIZE + 12) == 0x0005,
               "turning palette chords off restores default custom skill 3");
        expect((get_u16(fake.bytes, OBJS + 0x10 * KEY_OBJECT_SIZE + 12) & 0x0008) == 0,
               "turning palette chords off drops the palette from custom skill 1");
        pad_config_defaults(&cfg);
        cfg.bind[ACT_CUSTOM1].chord[0].buttons = (uint16_t)(pad_button_bit(BTN_LB) | pad_button_bit(BTN_X));
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "palette binds return to default");
        cfg.bind[ACT_INTERACT].chord[0].buttons = pad_button_bit(BTN_LT);
        g_write_count = 0;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "grab can be rebound to LT");
        expect(get_u32(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 16) == 0x0400, "interact uses the LT mask");
        expect(get_u32(fake.bytes, OBJS + 0x7E * KEY_OBJECT_SIZE + 16) == 0x2000, "interact does not rewrite the grab-item slot");
        expect((get_u16(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 12) & 0x0001) != 0, "interact stays enabled on LT");
        expect((get_u16(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 12) & 0x0008) == 0,
               "LT alone is the interact button, not a modifier");
        expect(g_write_count >= 3 && g_write_addrs[0] == OBJS + 0x02 * KEY_OBJECT_SIZE + 16 &&
                   g_write_addrs[1] == OBJS + 0x02 * KEY_OBJECT_SIZE + 20 &&
                   g_write_addrs[2] == OBJS + 0x02 * KEY_OBJECT_SIZE + 12,
               "interact writes the LT mask before the valid bit");
        cfg.bind[ACT_INTERACT].chord[0].buttons = PAD_CHORD_DEFAULT;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "interact can return to the game default");
        expect(get_u32(fake.bytes, OBJS + 0x02 * KEY_OBJECT_SIZE + 16) == 0x2000, "default restores interact to B");
        cfg.bind[ACT_CHAT].chord[0].buttons = 0;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "chat can be unbound");
        expect(get_u32(fake.bytes, OBJS + 0x39 * KEY_OBJECT_SIZE + 16) == 0, "unbound chat clears the chat slot");
        cfg.bind[ACT_MINIMAP].chord[0].buttons = pad_button_bit(BTN_LT);
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "mini-map can be rebound to LT");
        expect(get_u32(fake.bytes, OBJS + 0x69 * KEY_OBJECT_SIZE + 16) == 0x0400, "mini-map uses the LT mask");
        cfg.bind[ACT_CONFIRM].chord[0].buttons = PAD_CHORD_DEFAULT;
        expect(key_apply_table(&mem, PTRS, &layout, &masks, &cfg, original), "confirm can return to the game default");
        expect(get_u32(fake.bytes, OBJS + 0x3C * KEY_OBJECT_SIZE + 16) == 0x2000, "default restores confirm to B");
        cfg.bind[ACT_CONFIRM].chord[0].buttons = pad_button_bit(BTN_A);

        {
            uint32_t setting[PAD_SETTING_COUNT];
            uint32_t original_setting[PAD_SETTING_COUNT];
            memset(setting, 0, sizeof(setting));
            setting[0x1B] = 0x1000;
            setting[0x00] = 0x2000;
            setting[0x01] = 0x1000;
            setting[0x09] = 0x4000;
            setting[0x08] = 0x0100;
            setting[0x02] = 0x0010;
            setting[0x0A] = 0x8000;
            setting[0x20] = 0x2000;
            setting[0x24] = 0x2000;
            memcpy(original_setting, setting, sizeof(setting));
            expect(pad_setting_matches(setting, &masks), "pad setting table matches learned masks");
            cfg.bind[ACT_GRAB].chord[0].buttons = pad_button_bit(BTN_LT);
            cfg.bind[ACT_INTERACT].chord[0].buttons = pad_button_bit(BTN_B);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x1B] == 0x1000, "stage jump stays on A");
            expect(setting[0x00] == 0x1000, "menu confirm moves to A");
            expect(setting[0x01] == 0x2000, "menu cancel moves to B");
            expect(setting[0x20] == 0x2000, "interact prompt stays on B");
            expect(setting[0x24] == 0x0400, "grab prompt moves to LT");
            setting[0x21] = 0x0200;
            setting[0x22] = 0x0100;
            original_setting[0x21] = 0x0200;
            original_setting[0x22] = 0x0100;
            pad_bind_parse("LT", &cfg.bind[ACT_GUARD]);
            pad_bind_parse("None", &cfg.bind[ACT_ATTRACT]);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x22] == 0x0400, "left palette guide follows the left palette to LT");
            expect(setting[0x21] == 0, "unbound right palette clears its guide");
            pad_bind_parse("Default", &cfg.bind[ACT_GUARD]);
            pad_bind_parse("Default", &cfg.bind[ACT_ATTRACT]);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x22] == 0x0100 && setting[0x21] == 0x0200, "default palettes restore their guides");
            cfg.bind[ACT_MENU].chord[0].buttons = pad_button_bit(BTN_BACK);
            pad_setting_apply(setting, &masks, &cfg, original_setting);
            expect(setting[0x02] == 0x0020 && setting[0x37] == 0x0020, "game menu guide follows the menu button");
            pad_bind_parse("Default", &cfg.bind[ACT_MENU]);
        }

        {
            ChordTable chords;
            PadConfig shadow_cfg;
            uint16_t rt_x = (uint16_t)(pad_button_bit(BTN_RT) | pad_button_bit(BTN_X));
            uint16_t rb_x = (uint16_t)(pad_button_bit(BTN_RB) | pad_button_bit(BTN_X));
            pad_config_defaults(&shadow_cfg);
            shadow_cfg.bind[ACT_ELIXIR].chord[0].buttons = rt_x;
            chord_table_build(&chords, &shadow_cfg, &masks, original);
            expect(chord_table_shadowed(&chords, 0x0C, rt_x), "RT+X sets aside the normal attack on X");
            expect(!chord_table_shadowed(&chords, 0x59, rt_x), "RT+X fires the job action bound to it");
            expect(!chord_table_shadowed(&chords, 0x0C, pad_button_bit(BTN_X)), "X alone still attacks");
            expect(chord_table_shadowed(&chords, 0x0C, rb_x), "the right palette chord sets aside the normal attack");
            expect(!chord_table_shadowed(&chords, 0x3E, rt_x), "menu X is not set aside by a field chord");
            expect(!chord_table_shadowed(&chords, 0x38, rt_x), "a trigger-only binding is never set aside");
            expect(!chord_table_shadowed(&chords, 0x0C, (uint16_t)(pad_button_bit(BTN_LT) | pad_button_bit(BTN_X))),
                   "a held modifier with no chord of its own leaves X alone");
            shadow_cfg.enabled = 0;
            chord_table_build(&chords, &shadow_cfg, &masks, original);
            expect(!chord_table_shadowed(&chords, 0x0C, rt_x), "nothing is set aside while bindings are off");
        }

        {
            PadState now;
            PadState before;
            PadBind grab;
            memset(&now, 0, sizeof(now));
            memset(&before, 0, sizeof(before));
            pad_bind_parse("LT", &grab);
            now.lt = 200;
            expect(pad_bind_query(&grab, PAD_GET_TRG, &now, &before, 30), "grab trigger fires when LT goes down");
            before = now;
            expect(!pad_bind_query(&grab, PAD_GET_TRG, &now, &before, 30), "held LT is not a new grab trigger");
            expect(pad_bind_query(&grab, PAD_GET_ON, &now, &before, 30), "held LT keeps grab held");
        }

        free(fake.bytes);
    }

    if (g_fails) {
        fprintf(stderr, "%d checks failed\n", g_fails);
        return 1;
    }
    printf("all padbind checks passed\n");
    return 0;
}
