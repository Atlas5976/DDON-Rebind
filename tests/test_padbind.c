#include "../src/config.h"
#include "../src/padbind.h"

#include <stdio.h>
#include <string.h>

static int g_fails;

static void expect(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        g_fails++;
    }
}

int main(void) {
    PadConfig cfg;
    PadState physical;
    PadState mapped;

    pad_config_defaults(&cfg);
    memset(&physical, 0, sizeof(physical));
    physical.buttons = 0x1000; /* A */
    physical.lt = 200;
    physical.lx = 20000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.buttons == 0x1000, "default layout keeps A");
    expect(mapped.lt == 200, "default layout keeps LT");
    expect(mapped.lx == 20000, "default layout keeps left stick");

    cfg.bind[ACT_JUMP] = SRC_B;
    cfg.bind[ACT_INTERACT] = SRC_A;
    memset(&physical, 0, sizeof(physical));
    physical.buttons = 0x1000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.buttons == 0x2000, "physical A becomes virtual B after swap");

    memset(&physical, 0, sizeof(physical));
    physical.buttons = 0x2000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.buttons == 0x1000, "physical B becomes virtual A after swap");

    pad_config_defaults(&cfg);
    cfg.bind[ACT_DASH] = SRC_LB;
    memset(&physical, 0, sizeof(physical));
    physical.buttons = 0x0100;
    pad_remap(&physical, &mapped, &cfg);
    expect((mapped.buttons & 0x0040) != 0, "LB can be bound to dash");
    expect((mapped.buttons & 0x0100) != 0, "guard still fires while it remains bound to LB");

    cfg.bind[ACT_GUARD] = SRC_RB;
    pad_remap(&physical, &mapped, &cfg);
    expect((mapped.buttons & 0x0040) != 0, "dash stays on LB after guard moves");
    expect((mapped.buttons & 0x0100) == 0, "LB stops guarding after guard is rebound");
    physical.buttons = 0x0200;
    pad_remap(&physical, &mapped, &cfg);
    expect((mapped.buttons & 0x0100) != 0, "RB now reports guard");

    pad_config_defaults(&cfg);
    cfg.bind[ACT_MULTI] = SRC_A;
    memset(&physical, 0, sizeof(physical));
    physical.buttons = 0x1000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.lt == 255, "a button can drive the multi-shortcut trigger");

    pad_config_defaults(&cfg);
    cfg.bind[ACT_MOVE_X] = SRC_RX;
    cfg.bind[ACT_CAM_X] = SRC_LX;
    memset(&physical, 0, sizeof(physical));
    physical.lx = 12000;
    physical.rx = -9000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.lx == -9000, "move X can come from the right stick");
    expect(mapped.rx == 12000, "camera X can come from the left stick");

    pad_config_defaults(&cfg);
    cfg.invert[1] = 1;
    memset(&physical, 0, sizeof(physical));
    physical.ly = 15000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.ly == -15000, "move Y invert flips the axis");

    pad_config_defaults(&cfg);
    cfg.enabled = 0;
    cfg.bind[ACT_JUMP] = SRC_B;
    memset(&physical, 0, sizeof(physical));
    physical.buttons = 0x1000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.buttons == 0x1000, "disabled config passes input through");

    pad_config_defaults(&cfg);
    memset(&physical, 0, sizeof(physical));
    physical.lx = 1000;
    pad_remap(&physical, &mapped, &cfg);
    expect(mapped.lx == 0, "left stick deadzone clears small movement");

    {
        uint16_t vk = 0;
        pad_config_defaults(&cfg);
        cfg.bind[ACT_JUMP] = SRC_B;
        cfg.bind[ACT_INTERACT] = SRC_A;
        pad_remap_keystroke(0x5800, &vk, &cfg);
        expect(vk == 0x5801, "A keystroke becomes B after swap");
    }

    {
        const char *path = "/tmp/ddo_padbind_test.ini";
        PadConfig loaded;
        pad_config_defaults(&cfg);
        cfg.bind[ACT_GUARD] = SRC_RB;
        cfg.invert[2] = 1;
        expect(pad_config_save(path, &cfg), "config save");
        expect(pad_config_load(path, &loaded), "config load");
        expect(loaded.bind[ACT_GUARD] == SRC_RB, "saved guard binding reloads");
        expect(loaded.invert[2] == 1, "saved camera invert reloads");
    }

    if (g_fails) {
        fprintf(stderr, "%d checks failed\n", g_fails);
        return 1;
    }
    printf("all padbind checks passed\n");
    return 0;
}
