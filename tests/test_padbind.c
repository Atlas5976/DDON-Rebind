#include "../src/capture.h"
#include "../src/config.h"
#include "../src/inputsplit.h"
#include "../src/jobscan.h"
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

static int fake_in_image(void *ctx, uintptr_t addr) {
    (void)ctx;
    return addr >= 0x10000 && addr < 0x11000;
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
    expect(pad_tab_count() == 5 && strcmp(pad_tab_label(PAD_TAB_OPTIONS), "Options") == 0,
           "options is the fifth tab");
    expect(pad_tab_action_count(0) + pad_tab_action_count(1) + pad_tab_action_count(2) + pad_tab_action_count(3) ==
               PAD_ACT_COUNT,
           "every action belongs to one tab");
    pad_set_vocation(4);
    expect(strcmp(pad_action_label(ACT_JOB1), "Holy Aura") == 0 && strcmp(pad_action_label(ACT_JOB2), "Field Shift") == 0,
           "priest job actions use the priest names");
    expect(!pad_action_available(ACT_JOB3) && !pad_action_available(ACT_GUARD),
           "priest has no third job action or guard");
    pad_set_vocation(1);
    expect(strcmp(pad_action_label(ACT_GUARD), "Guard") == 0 && !pad_action_available(ACT_JOB1) &&
               !pad_action_available(ACT_ELIXIR),
           "fighter keeps guard and has no elixir action");
    pad_set_vocation(6);
    expect(strcmp(pad_action_label(ACT_JOB3), "Back Move") == 0 && pad_action_available(ACT_JOB3) &&
               !pad_action_available(ACT_JOB1),
           "sorcerer keeps only the back move job action");
    pad_set_vocation(10);
    expect(strcmp(pad_action_label(ACT_ELIXIR), "Attack Boost") == 0 &&
               strcmp(pad_action_label(ACT_JOB1), "Heal Boost") == 0 && pad_action_available(ACT_ELIXIR),
           "spirit lancer renames the elixir slot to Attack Boost");
    pad_set_vocation(0);
    expect(strcmp(pad_action_label(ACT_GUARD), "Job action 1") == 0 &&
               strcmp(pad_action_label(ACT_JOB1), "Job action 4") == 0 && pad_action_available(ACT_GUARD),
           "unknown vocation keeps the generic job action rows");
    {
        int action;
        int hints_ok = 1;
        for (action = 0; action < PAD_ACT_COUNT; action++) {
            const char *hint = pad_action_hint(action);
            const char *dot = hint ? strchr(hint, '.') : NULL;
            if (!hint || !hint[0] || !dot || dot[1] != 0 || strchr(dot + 1, '.')) {
                hints_ok = 0;
            }
        }
        pad_set_vocation(10);
        for (action = 0; action < PAD_ACT_COUNT; action++) {
            const char *hint = pad_action_hint(action);
            const char *dot = hint ? strchr(hint, '.') : NULL;
            if (!hint || !hint[0] || !dot || dot[1] != 0 || strchr(dot + 1, '.')) {
                hints_ok = 0;
            }
        }
        pad_set_vocation(0);
        expect(hints_ok, "every action has one tooltip sentence");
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
        expect(pad_capture_update(&capture, &state, 1600) == PAD_CAPTURE_LISTEN, "adding X while LB is held keeps listening");
        memset(&state, 0, sizeof(state));
        expect(pad_capture_update(&capture, &state, 1800) == PAD_CAPTURE_DONE, "releasing the held chord finishes capture");
        captured.buttons = capture.chord;
        pad_chord_format(captured, text, (int)sizeof(text));
        expect(strcmp(text, "LB+X") == 0, "held LB and X become the chord LB+X");

        pad_capture_start(&capture, 30);
        memset(&state, 0, sizeof(state));
        pad_capture_update(&capture, &state, 0);
        expect(pad_capture_update(&capture, &state, 5000) == PAD_CAPTURE_TIMEOUT,
               "five seconds with no controller input leaves the binding unchanged");

        pad_capture_start(&capture, 30);
        pad_capture_update(&capture, &state, 0);
        state.lt = 200;
        state.buttons = 0x1000;
        pad_capture_update(&capture, &state, 200);
        expect(pad_capture_update(&capture, &state, 5200) == PAD_CAPTURE_DONE,
               "a chord still held when the five seconds end is kept");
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

    {
        const char *path = "build/test_profiles.ini";
        PadProfiles profiles;
        PadConfig live;
        FILE *file;
        pad_profiles_defaults(&profiles);
        profiles.shared.bind[ACT_JUMP].chord[0].buttons = pad_button_bit(BTN_A);
        profiles.have_job[4] = 1;
        profiles.job[4] = profiles.shared;
        profiles.job[4].bind[ACT_JUMP].chord[0].buttons = pad_button_bit(BTN_X);
        expect(pad_profiles_save(path, &profiles), "job profile save");
        expect(pad_profiles_load(path, &profiles) && profiles.have_job[4] && !profiles.have_job[1],
               "saved priest profile loads and fighter stays shared");
        pad_profiles_select(&profiles, 4, &live);
        expect(live.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_X), "priest profile replaces the shared jump");
        pad_profiles_select(&profiles, 1, &live);
        expect(live.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A), "fighter without a profile keeps shared jump");
        profiles.profiles_enabled = 0;
        pad_profiles_select(&profiles, 4, &live);
        expect(live.bind[ACT_JUMP].chord[0].buttons == pad_button_bit(BTN_A),
               "job profiles off keeps the shared bindings");
        file = fopen(path, "rb");
        expect(file != NULL, "profile file exists");
        if (file) {
            fclose(file);
        }
        remove(path);
    }

    {
        unsigned char *bytes = (unsigned char *)calloc(1, 0x1C000);
        FakeMem fake;
        JobScanMem mem;
        int job = 0;
        uintptr_t owner = 0;
        uintptr_t player = 0;
        uintptr_t info = 0;
        uint32_t job_off = 0;
        int index;
        expect(bytes != NULL, "job scan fixture");
        if (bytes) {
            fake.bytes = bytes;
            fake.size = 0x1C000;
            put_u32(bytes, 0x10000, 0x10100);
            put_u32(bytes, 0x10100, 0x10200);
            put_u32(bytes, 0x11000, 0x10000);
            bytes[0x11000 + JOB_CONTEXT_ID_OFF] = JOB_PLAYER_INFO_ID;
            put_u32(bytes, 0x11000 + JOB_CONTEXT_OWNER_OFF, 0x18000);
            bytes[0x11000 + JOB_CONTEXT_JOB_OFF] = 5;
            put_u32(bytes, 0x18000, 0x10000);
            put_u32(bytes, 0x18000 + 64, 0x11000);
            put_u32(bytes, 0x12000, 0x10000);
            put_u32(bytes, 0x12000 + JOB_MANAGER_PLAYER_OFF, 0x14000);
            put_u32(bytes, 0x12000 + JOB_MANAGER_LIST_OFF, 0x10000);
            put_u32(bytes, 0x12000 + JOB_MANAGER_LIST_OFF + JOB_MANAGER_LIST_STRIDE, 0x10000);
            put_u32(bytes, 0x12000 + JOB_MANAGER_LIST_OFF + JOB_MANAGER_LIST_STRIDE * 2, 0x10000);
            put_u32(bytes, 0x14000, 0x10000);
            bytes[0x14000 + JOB_CONTEXT_ID_OFF] = JOB_PLAYER_CONTEXT_ID;
            put_u32(bytes, 0x14040, 0x10000);
            bytes[0x14040 + JOB_CONTEXT_ID_OFF] = 2;
            put_u32(bytes, 0x14040 + JOB_CONTEXT_OWNER_OFF, 0x18000);
            bytes[0x14040 + JOB_CONTEXT_JOB_OFF] = 4;
            put_u32(bytes, 0x14200, 0x10000);
            bytes[0x14200 + JOB_CONTEXT_ID_OFF] = JOB_PLAYER_INFO_ID;
            put_u32(bytes, 0x14200 + JOB_CONTEXT_OWNER_OFF, 0x18000);
            bytes[0x14200 + JOB_CONTEXT_JOB_OFF] = 0xFF;
            put_u32(bytes, 0x14200 + 32, 0x14000);
            for (index = 0; index < 10; index++) {
                put_u32(bytes, 0x14200 + 128 + index * JOB_INFO_STRIDE, 0x10100);
            }
            put_u32(bytes, 0x18000 + 64, 0x11000);
            mem.read = fake_read;
            mem.in_image = fake_in_image;
            mem.ctx = &fake;
            expect(jobscan_match(&mem, 0x11000, &job, &owner) && job == 5 && owner == 0x18000,
                   "job scan reads the vocation from the player context");
            bytes[0x11000 + JOB_CONTEXT_JOB_OFF] = 8;
            expect(jobscan_read_job(&mem, 0x11000, 0x18000, &job) && job == 8,
                   "job scan notices a vocation change");
            put_u32(bytes, 0x18000 + 64, 0);
            put_u32(bytes, 0x18000 + JOB_OWNER_SCAN_BYTES - 4, 0x11000);
            expect(jobscan_owner_points_back(&mem, 0x18000, 0x11000),
                   "job scan finds the owner pointer at the end of the player object");
            put_u32(bytes, 0x18000 + 64, 0x14200);
            put_u32(bytes, 0x18000 + 68, 0x14040);
            put_u32(bytes, 0x14100, 0x10000);
            bytes[0x14100 + JOB_CONTEXT_ID_OFF] = JOB_PLAYER_INFO_ID;
            put_u32(bytes, 0x14100 + JOB_CONTEXT_OWNER_OFF, 0x17100);
            bytes[0x14100 + JOB_CONTEXT_JOB_OFF] = 4;
            put_u32(bytes, 0x17100, 0x10000);
            put_u32(bytes, 0x17100 + 64, 0x14100);
            expect(jobscan_manager_player(&mem, 0x12000, &player) && player == 0x14000,
                   "job scan finds the local player from the context manager");
            expect(jobscan_find_player_info(&mem, player, &info, &owner, &job, &job_off) && info == 0x14200 && job == 0 &&
                       job_off == JOB_CONTEXT_JOB_OFF,
                   "job scan waits while the login vocation is unset");
            bytes[0x14200 + JOB_CONTEXT_JOB_OFF] = 10;
            expect(jobscan_find_player_info(&mem, player, &info, &owner, &job, &job_off) && info == 0x14200 && job == 10,
                   "job scan ignores a linked Priest decoy that is not the player info");
            expect(jobscan_logged_in_job(&mem, info, owner, &job) && job == 10,
                   "job scan publishes the vocation after login");
            bytes[0x14200 + JOB_CONTEXT_JOB_OFF] = 5;
            expect(jobscan_logged_in_job(&mem, info, owner, &job) && job == 5,
                   "job scan notices a vocation change after login");
            put_u32(bytes, 0x18000, 0x10000);
            put_u32(bytes, 0x17000, 0x10000);
            put_u32(bytes, 0x14200 + JOB_CONTEXT_OWNER_OFF, 0x17000);
            put_u32(bytes, 0x17000 + 64, 0x14200);
            fake.size = 0x14000 + 14992;
            expect(jobscan_find_player_info(&mem, player, &info, &owner, &job, &job_off) && info == 0x14200 && job == 5,
                   "job scan reads the vocation when the player context ends before 15008 bytes");
            fake.size = 0x1C000;
            put_u32(bytes, 0x14100 + JOB_CONTEXT_OWNER_OFF, 0);
            put_u32(bytes, 0x17100 + 64, 0);
            put_u32(bytes, 0x14200 + JOB_CONTEXT_OWNER_OFF, 0);
            put_u32(bytes, 0x17000 + 64, 0);
            put_u32(bytes, 0x14300, 0x10000);
            bytes[0x14300 + JOB_CONTEXT_ID_OFF] = JOB_PLAYER_INFO_ID;
            bytes[0x14300 + JOB_CONTEXT_JOB_OFF] = 4;
            expect(!jobscan_find_player_info(&mem, player, &info, &owner, &job, &job_off),
                   "job scan rejects an unlinked Priest object");
            put_u32(bytes, 0x14200 + 24, 0x17000);
            bytes[0x14200 + 28] = 11;
            put_u32(bytes, 0x17000 + 64, 0x14200);
            expect(jobscan_find_player_info(&mem, player, &info, &owner, &job, &job_off) && info == 0x14200 && job == 11 &&
                       job_off == 28,
                   "job scan reads the vocation from the byte after the owner pointer");
            expect(jobscan_read_info_job(&mem, info, job_off, &job) && job == 11,
                   "job scan rereads the live vocation from the player info");
            bytes[0x14200 + 28] = 10;
            expect(jobscan_read_info_job(&mem, info, job_off, &job) && job == 10,
                   "job scan notices a later vocation change");
            free(bytes);
        }
    }

    if (g_fails) {
        fprintf(stderr, "%d checks failed\n", g_fails);
        return 1;
    }
    printf("all padbind checks passed\n");
    return 0;
}
