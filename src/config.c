#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ieq_section(const char *a, const char *b);

static void trim(char *text) {
    char *start = text;
    char *end;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    if (start != text) {
        memmove(text, start, strlen(start) + 1);
    }
    end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        end--;
    }
    *end = 0;
}

static int parse_bool(const char *value) {
    return strcmp(value, "1") == 0 || strcmp(value, "ON") == 0 || strcmp(value, "on") == 0 ||
           strcmp(value, "true") == 0 || strcmp(value, "TRUE") == 0;
}

int pad_config_load(const char *path, PadConfig *cfg) {
    FILE *file;
    char line[256];
    char section[32];

    pad_config_defaults(cfg);
    file = fopen(path, "rb");
    if (!file) {
        return 0;
    }

    section[0] = 0;
    while (fgets(line, sizeof(line), file)) {
        char *eq;
        trim(line);
        if (line[0] == 0 || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (close) {
                *close = 0;
                strncpy(section, line + 1, sizeof(section) - 1);
                section[sizeof(section) - 1] = 0;
            }
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) {
            continue;
        }
        *eq = 0;
        trim(line);
        trim(eq + 1);
        if (ieq_section(section, "PadBind")) {
            if (ieq_section(line, "Enabled")) {
                cfg->enabled = parse_bool(eq + 1);
            } else if (ieq_section(line, "TriggerThreshold")) {
                cfg->trigger_threshold = atoi(eq + 1);
            } else if (ieq_section(line, "LeftDeadzone")) {
                cfg->left_deadzone = atoi(eq + 1);
            } else if (ieq_section(line, "RightDeadzone")) {
                cfg->right_deadzone = atoi(eq + 1);
            } else if (ieq_section(line, "InvertMoveX")) {
                cfg->invert[0] = parse_bool(eq + 1);
            } else if (ieq_section(line, "InvertMoveY")) {
                cfg->invert[1] = parse_bool(eq + 1);
            } else if (ieq_section(line, "InvertCameraX")) {
                cfg->invert[2] = parse_bool(eq + 1);
            } else if (ieq_section(line, "InvertCameraY")) {
                cfg->invert[3] = parse_bool(eq + 1);
            }
        } else if (ieq_section(section, "Bindings")) {
            int action = pad_action_from_key(line);
            int source = pad_source_from_key(eq + 1);
            if (action >= 0 && source >= 0) {
                if (pad_action_is_axis(action) && source != SRC_NONE && !pad_source_is_axis(source)) {
                    continue;
                }
                if (!pad_action_is_axis(action) && pad_source_is_axis(source)) {
                    continue;
                }
                cfg->bind[action] = source;
            }
        }
    }

    fclose(file);
    return 1;
}

static int ieq_section(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == *b;
}

int pad_config_save(const char *path, const PadConfig *cfg) {
    FILE *file = fopen(path, "wb");
    int action;
    if (!file) {
        return 0;
    }
    fprintf(file, "; Dragon's Dogma Online controller bindings\r\n");
    fprintf(file, "; The game keeps reading its usual Xbox layout. This file chooses which\r\n");
    fprintf(file, "; physical control produces each of those inputs.\r\n\r\n");
    fprintf(file, "[PadBind]\r\n");
    fprintf(file, "Enabled=%d\r\n", cfg->enabled ? 1 : 0);
    fprintf(file, "TriggerThreshold=%d\r\n", cfg->trigger_threshold);
    fprintf(file, "LeftDeadzone=%d\r\n", cfg->left_deadzone);
    fprintf(file, "RightDeadzone=%d\r\n", cfg->right_deadzone);
    fprintf(file, "InvertMoveX=%d\r\n", cfg->invert[0] ? 1 : 0);
    fprintf(file, "InvertMoveY=%d\r\n", cfg->invert[1] ? 1 : 0);
    fprintf(file, "InvertCameraX=%d\r\n", cfg->invert[2] ? 1 : 0);
    fprintf(file, "InvertCameraY=%d\r\n", cfg->invert[3] ? 1 : 0);
    fprintf(file, "\r\n[Bindings]\r\n");
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        fprintf(file, "%s=%s\r\n", pad_action_key(action), pad_source_key(cfg->bind[action]));
    }
    fclose(file);
    return 1;
}
