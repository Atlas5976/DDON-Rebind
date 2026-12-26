#define _DEFAULT_SOURCE
#include "config.h"
#include "padbind.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MAX_PADS 8

typedef struct LinuxPad {
    int fd;
    int abs_min[ABS_CNT];
    int abs_max[ABS_CNT];
    int lt_code;
    int rt_code;
} LinuxPad;

static PadConfig g_cfg;
static char g_ini_path[512];
static LinuxPad g_pads[MAX_PADS];
static int g_pad_count;
static PadState g_live;

static void usage(void) {
    fprintf(stderr,
            "usage: ddo-padbind [--ini PATH] [command]\n"
            "  (no command)     interactive binder\n"
            "  list             print the current actions\n"
            "  set ACTION CHORD bind one action, for example: set Confirm A\n"
            "  bind ACTION      wait for a controller button or chord\n"
            "  default ACTION   restore the binding the game ships with\n"
            "  unbind ACTION    clear the action\n"
            "  option NAME on|off  change an option, for example: option PaletteChords off\n"
            "  defaults         A jumps and confirms\n"
            "  game-layout      confirm on B, cancel on A\n");
}

static int button_from_code(int code) {
    switch (code) {
    case BTN_SOUTH:
        return BTN_A;
    case BTN_EAST:
        return BTN_B;
    case BTN_WEST:
        return BTN_X;
    case BTN_NORTH:
        return BTN_Y;
    case BTN_TL:
        return BTN_LB;
    case BTN_TR:
        return BTN_RB;
    case BTN_TL2:
        return BTN_LT;
    case BTN_TR2:
        return BTN_RT;
    case BTN_THUMBL:
        return BTN_LS;
    case BTN_THUMBR:
        return BTN_RS;
    case BTN_START:
        return BTN_START;
    case BTN_SELECT:
        return BTN_BACK;
    case BTN_DPAD_UP:
        return BTN_DPAD_UP;
    case BTN_DPAD_DOWN:
        return BTN_DPAD_DOWN;
    case BTN_DPAD_LEFT:
        return BTN_DPAD_LEFT;
    case BTN_DPAD_RIGHT:
        return BTN_DPAD_RIGHT;
    default:
        return -1;
    }
}

static int has_event_bit(int fd, int type, int code) {
    unsigned long bits[(KEY_MAX / (8 * sizeof(unsigned long))) + 1];
    memset(bits, 0, sizeof(bits));
    if (ioctl(fd, EVIOCGBIT(type, sizeof(bits)), bits) < 0) {
        return 0;
    }
    return (bits[code / (8 * sizeof(unsigned long))] >> (code % (8 * sizeof(unsigned long)))) & 1;
}

static void open_pads(void) {
    DIR *dir = opendir("/dev/input");
    struct dirent *entry;
    if (!dir) {
        return;
    }
    while ((entry = readdir(dir)) != NULL && g_pad_count < MAX_PADS) {
        char path[300];
        int fd;
        struct input_absinfo info;
        LinuxPad *pad;
        if (strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        if (!has_event_bit(fd, EV_KEY, BTN_SOUTH) && !has_event_bit(fd, EV_KEY, BTN_A) &&
            !has_event_bit(fd, EV_KEY, BTN_GAMEPAD)) {
            close(fd);
            continue;
        }
        pad = &g_pads[g_pad_count++];
        memset(pad, 0, sizeof(*pad));
        pad->fd = fd;
        pad->lt_code = has_event_bit(fd, EV_ABS, ABS_Z) ? ABS_Z : ABS_BRAKE;
        pad->rt_code = has_event_bit(fd, EV_ABS, ABS_RZ) ? ABS_RZ : ABS_GAS;
        if (ioctl(fd, EVIOCGABS(pad->lt_code), &info) == 0) {
            pad->abs_min[pad->lt_code] = info.minimum;
            pad->abs_max[pad->lt_code] = info.maximum;
        }
        if (ioctl(fd, EVIOCGABS(pad->rt_code), &info) == 0) {
            pad->abs_min[pad->rt_code] = info.minimum;
            pad->abs_max[pad->rt_code] = info.maximum;
        }
    }
    closedir(dir);
}

static uint8_t scale_trigger(const LinuxPad *pad, int code, int value) {
    int min = pad->abs_min[code];
    int max = pad->abs_max[code];
    if (max <= min) {
        return value > 0 ? 255 : 0;
    }
    if (value < min) {
        value = min;
    }
    if (value > max) {
        value = max;
    }
    return (uint8_t)(((value - min) * 255) / (max - min));
}

static int read_pad(PadState *state) {
    int i;
    if (g_pad_count == 0) {
        return 0;
    }
    for (i = 0; i < g_pad_count; i++) {
        struct input_event event;
        LinuxPad *pad = &g_pads[i];
        while (read(pad->fd, &event, sizeof(event)) == (ssize_t)sizeof(event)) {
            int button;
            if (event.type == EV_KEY) {
                button = button_from_code(event.code);
                if (button >= 0) {
                    uint16_t mask = pad_xinput_mask(button);
                    if (button == BTN_LT) {
                        g_live.lt = event.value ? 255 : 0;
                    } else if (button == BTN_RT) {
                        g_live.rt = event.value ? 255 : 0;
                    } else if (event.value) {
                        g_live.buttons |= mask;
                    } else {
                        g_live.buttons &= (uint16_t)~mask;
                    }
                }
            } else if (event.type == EV_ABS) {
                if (event.code == ABS_HAT0X) {
                    g_live.buttons &= (uint16_t)~(pad_xinput_mask(BTN_DPAD_LEFT) | pad_xinput_mask(BTN_DPAD_RIGHT));
                    if (event.value < 0) {
                        g_live.buttons |= pad_xinput_mask(BTN_DPAD_LEFT);
                    } else if (event.value > 0) {
                        g_live.buttons |= pad_xinput_mask(BTN_DPAD_RIGHT);
                    }
                } else if (event.code == ABS_HAT0Y) {
                    g_live.buttons &= (uint16_t)~(pad_xinput_mask(BTN_DPAD_UP) | pad_xinput_mask(BTN_DPAD_DOWN));
                    if (event.value < 0) {
                        g_live.buttons |= pad_xinput_mask(BTN_DPAD_UP);
                    } else if (event.value > 0) {
                        g_live.buttons |= pad_xinput_mask(BTN_DPAD_DOWN);
                    }
                } else if (event.code == pad->lt_code) {
                    g_live.lt = scale_trigger(pad, pad->lt_code, event.value);
                } else if (event.code == pad->rt_code) {
                    g_live.rt = scale_trigger(pad, pad->rt_code, event.value);
                }
            }
        }
    }
    *state = g_live;
    return 1;
}

static int button_down(const PadState *state, int button) {
    uint16_t mask = pad_xinput_mask(button);
    int threshold = g_cfg.trigger_threshold;
    if (threshold < 1) {
        threshold = 1;
    }
    if (button == BTN_LT) {
        return state->lt >= threshold;
    }
    if (button == BTN_RT) {
        return state->rt >= threshold;
    }
    return mask != 0 && (state->buttons & mask) != 0;
}

static void print_list(void) {
    int action;
    int option;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        char bind[96];
        pad_effective_format(&g_cfg, action, bind, (int)sizeof(bind));
        printf("%2d  %-10s  %-28s  %s\n", action + 1, pad_tab_label(pad_action_tab(action)), pad_action_label(action),
               bind);
    }
    for (option = 0; option < PAD_OPT_COUNT; option++) {
        printf("    %-10s  %-28s  %s  (%s)\n", pad_tab_label(PAD_TAB_OPTIONS), pad_option_label(option),
               pad_option_get(&g_cfg, option) ? "On" : "Off", pad_option_key(option));
    }
}

static int save_config(void) {
    if (!pad_config_save(g_ini_path, &g_cfg)) {
        fprintf(stderr, "could not write %s\n", g_ini_path);
        return 0;
    }
    printf("saved %s\n", g_ini_path);
    return 1;
}

static int parse_action(const char *text) {
    int action = pad_action_from_key(text);
    char *end = NULL;
    long index;
    if (action >= 0) {
        return action;
    }
    index = strtol(text, &end, 10);
    if (end && *end == 0 && index >= 1 && index <= PAD_ACT_COUNT) {
        return (int)index - 1;
    }
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        if (strcmp(text, pad_action_label(action)) == 0) {
            return action;
        }
    }
    return -1;
}

static int set_action(int action, const char *chord) {
    PadBind bind;
    if (action < 0 || !pad_bind_parse(chord, &bind)) {
        fprintf(stderr, "could not bind that action\n");
        return 0;
    }
    g_cfg.bind[action] = bind;
    return 1;
}

static int wait_for_chord(PadChord *chord) {
    PadState state;
    PadState prev;
    uint16_t pending = 0;
    int saw_mod = 0;
    if (g_pad_count == 0) {
        fprintf(stderr, "no Linux gamepad found. Use set ACTION CHORD, or check /dev/input permissions.\n");
        return 0;
    }
    memset(&prev, 0, sizeof(prev));
    printf("Press a button. Hold LB, RB, LT, RT, LS, or RS first for a combination.\n");
    for (;;) {
        int button;
        uint16_t mods = 0;
        if (!read_pad(&state)) {
            return 0;
        }
        for (button = 0; button < PAD_BTN_COUNT; button++) {
            if (pad_button_is_modifier(button) && button_down(&state, button)) {
                mods |= pad_button_bit(button);
            }
        }
        if (mods) {
            pending |= mods;
            saw_mod = 1;
        }
        for (button = 0; button < PAD_BTN_COUNT; button++) {
            if (pad_button_is_modifier(button)) {
                continue;
            }
            if (button_down(&state, button) && !button_down(&prev, button)) {
                chord->buttons = (uint16_t)(pad_button_bit(button) | pending | mods);
                return 1;
            }
        }
        if (saw_mod && mods == 0) {
            chord->buttons = pending;
            return 1;
        }
        prev = state;
        usleep(16000);
    }
}

static void interactive(void) {
    char line[160];
    print_list();
    printf("Commands: bind N, set N CHORD, default N, unbind N, defaults, game-layout, save, quit\n");
    while (printf("> "), fflush(stdout), fgets(line, sizeof(line), stdin)) {
        char cmd[32];
        char arg1[64];
        char arg2[96];
        int n = sscanf(line, "%31s %63s %95[^\n]", cmd, arg1, arg2);
        if (n <= 0) {
            continue;
        }
        if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
            break;
        }
        if (strcmp(cmd, "list") == 0) {
            print_list();
        } else if (strcmp(cmd, "save") == 0) {
            save_config();
        } else if (strcmp(cmd, "defaults") == 0) {
            pad_config_defaults(&g_cfg);
            print_list();
        } else if (strcmp(cmd, "game-layout") == 0) {
            pad_config_game_layout(&g_cfg);
            print_list();
        } else if (strcmp(cmd, "bind") == 0 && n >= 2) {
            int action = parse_action(arg1);
            PadChord chord;
            if (action < 0) {
                fprintf(stderr, "unknown action\n");
            } else if (wait_for_chord(&chord)) {
                char text[64];
                g_cfg.bind[action].chord[0] = chord;
                g_cfg.bind[action].chord[1].buttons = 0;
                pad_chord_format(chord, text, (int)sizeof(text));
                printf("%s -> %s\n", pad_action_label(action), text);
            }
        } else if (strcmp(cmd, "set") == 0 && n >= 3) {
            int action = parse_action(arg1);
            if (set_action(action, arg2)) {
                printf("updated\n");
            }
        } else if ((strcmp(cmd, "default") == 0 || strcmp(cmd, "keep") == 0) && n >= 2) {
            int action = parse_action(arg1);
            if (action >= 0) {
                g_cfg.bind[action].chord[0].buttons = PAD_CHORD_KEEP;
                g_cfg.bind[action].chord[1].buttons = 0;
            }
        } else if (strcmp(cmd, "unbind") == 0 && n >= 2) {
            int action = parse_action(arg1);
            if (action >= 0) {
                memset(&g_cfg.bind[action], 0, sizeof(g_cfg.bind[action]));
            }
        } else {
            printf("unknown command\n");
        }
    }
}

int main(int argc, char **argv) {
    const char *command;
    int argi = 1;
    char exe_dir[512];

    snprintf(g_ini_path, sizeof(g_ini_path), "ddo_padbind.ini");
    if (readlink("/proc/self/exe", exe_dir, sizeof(exe_dir) - 1) > 0) {
        char *slash = strrchr(exe_dir, '/');
        if (slash) {
            slash[1] = 0;
            snprintf(g_ini_path, sizeof(g_ini_path), "%sddo_padbind.ini", exe_dir);
        }
    }

    if (argi < argc && strcmp(argv[argi], "--ini") == 0) {
        if (argi + 1 >= argc) {
            usage();
            return 1;
        }
        snprintf(g_ini_path, sizeof(g_ini_path), "%s", argv[argi + 1]);
        argi += 2;
    }
    if (argi < argc && (strcmp(argv[argi], "-h") == 0 || strcmp(argv[argi], "--help") == 0)) {
        usage();
        return 0;
    }

    if (!pad_config_load(g_ini_path, &g_cfg)) {
        pad_config_defaults(&g_cfg);
    }
    open_pads();

    if (argi >= argc) {
        interactive();
        return 0;
    }
    command = argv[argi];
    if (strcmp(command, "list") == 0) {
        print_list();
        return 0;
    }
    if (strcmp(command, "defaults") == 0) {
        pad_config_defaults(&g_cfg);
        return save_config() ? 0 : 1;
    }
    if (strcmp(command, "game-layout") == 0) {
        pad_config_game_layout(&g_cfg);
        return save_config() ? 0 : 1;
    }
    if (strcmp(command, "set") == 0 && argi + 2 < argc) {
        char chord[96];
        int i;
        chord[0] = 0;
        for (i = argi + 2; i < argc; i++) {
            if (chord[0]) {
                strncat(chord, " ", sizeof(chord) - strlen(chord) - 1);
            }
            strncat(chord, argv[i], sizeof(chord) - strlen(chord) - 1);
        }
        if (!set_action(parse_action(argv[argi + 1]), chord)) {
            return 1;
        }
        return save_config() ? 0 : 1;
    }
    if ((strcmp(command, "default") == 0 || strcmp(command, "keep") == 0 || strcmp(command, "unbind") == 0) &&
        argi + 1 < argc) {
        int action = parse_action(argv[argi + 1]);
        if (action < 0) {
            fprintf(stderr, "unknown action\n");
            return 1;
        }
        if (strcmp(command, "unbind") != 0) {
            g_cfg.bind[action].chord[0].buttons = PAD_CHORD_DEFAULT;
        } else {
            memset(&g_cfg.bind[action], 0, sizeof(g_cfg.bind[action]));
        }
        g_cfg.bind[action].chord[1].buttons = 0;
        return save_config() ? 0 : 1;
    }
    if (strcmp(command, "option") == 0 && argi + 2 < argc) {
        const char *value = argv[argi + 2];
        int option;
        for (option = 0; option < PAD_OPT_COUNT; option++) {
            if (strcasecmp(argv[argi + 1], pad_option_key(option)) == 0) {
                break;
            }
        }
        if (option >= PAD_OPT_COUNT) {
            fprintf(stderr, "unknown option\n");
            return 1;
        }
        if (strcasecmp(value, "on") == 0 || strcmp(value, "1") == 0) {
            pad_option_set(&g_cfg, option, 1);
        } else if (strcasecmp(value, "off") == 0 || strcmp(value, "0") == 0) {
            pad_option_set(&g_cfg, option, 0);
        } else {
            fprintf(stderr, "use on or off\n");
            return 1;
        }
        return save_config() ? 0 : 1;
    }
    if (strcmp(command, "bind") == 0 && argi + 1 < argc) {
        int action = parse_action(argv[argi + 1]);
        PadChord chord;
        if (action < 0 || !wait_for_chord(&chord)) {
            return 1;
        }
        g_cfg.bind[action].chord[0] = chord;
        g_cfg.bind[action].chord[1].buttons = 0;
        return save_config() ? 0 : 1;
    }
    usage();
    return 1;
}
