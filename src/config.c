#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ieq_section(const char *a, const char *b);

#define VOCATION_PREFIX "Bindings."

static int vocation_section(const char *section) {
    size_t len = sizeof(VOCATION_PREFIX) - 1;
    char head[sizeof(VOCATION_PREFIX)];
    if (strlen(section) <= len) {
        return -1;
    }
    memcpy(head, section, len);
    head[len] = 0;
    if (!ieq_section(head, VOCATION_PREFIX)) {
        return -1;
    }
    return pad_voc_from_key(section + len);
}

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
    unsigned char seen[PAD_ACT_COUNT];
    int pass;

    pad_config_defaults(cfg);
    file = fopen(path, "rb");
    if (!file) {
        return 0;
    }

    memset(seen, 0, sizeof(seen));
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            rewind(file);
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
            if (pass == 0 && ieq_section(section, "PadBind")) {
                if (ieq_section(line, "Enabled")) {
                    cfg->enabled = parse_bool(eq + 1);
                } else if (ieq_section(line, "TriggerThreshold")) {
                    cfg->trigger_threshold = atoi(eq + 1);
                }
            } else if (pass == 0 && ieq_section(section, "Options")) {
                int option;
                for (option = 0; option < PAD_OPT_COUNT; option++) {
                    if (ieq_section(line, pad_option_key(option))) {
                        pad_option_set(cfg, option, parse_bool(eq + 1));
                    }
                }
            } else if (pass == 0 && vocation_section(section) > 0) {
                int voc = vocation_section(section);
                int action = pad_action_from_key(line);
                PadBind bind;
                if (action >= 0 && pad_bind_parse(eq + 1, &bind)) {
                    pad_profile_set(cfg, voc, action, &bind);
                }
            } else if (ieq_section(section, "Bindings")) {
                int action = pad_action_from_key(line);
                PadBind bind;
                int canonical = action >= 0 && ieq_section(line, pad_action_key(action));
                if (action < 0 || !pad_bind_parse(eq + 1, &bind)) {
                    continue;
                }
                if (pass == 0 && canonical) {
                    cfg->bind[action] = bind;
                    seen[action] = 1;
                } else if (pass == 1 && !canonical && !seen[action]) {
                    cfg->bind[action] = bind;
                    seen[action] = 1;
                }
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
    int option;
    int voc;
    if (!file) {
        return 0;
    }
    fprintf(file, "; Dragon's Dogma Online action bindings\r\n");
    fprintf(file, "; Each line is one game action. Use a button, or a chord such as LB+X.\r\n");
    fprintf(file, "; Default restores the binding the game ships with. None unbinds it.\r\n");
    fprintf(file, "; A second binding can follow a bar, for example Jump=A|LB+A.\r\n");
    fprintf(file, "; [Bindings.<Vocation>] sections, such as [Bindings.ShieldSage], override [Bindings]\r\n");
    fprintf(file, "; while you play that vocation.\r\n\r\n");
    fprintf(file, "[PadBind]\r\n");
    fprintf(file, "Enabled=%d\r\n", cfg->enabled ? 1 : 0);
    fprintf(file, "TriggerThreshold=%d\r\n", cfg->trigger_threshold);
    fprintf(file, "\r\n[Options]\r\n");
    fprintf(file, "; PaletteChords=1 adds the Left Palette button to custom skills 1-2 and the Right Palette button to 3-4.\r\n");
    for (option = 0; option < PAD_OPT_COUNT; option++) {
        fprintf(file, "%s=%d\r\n", pad_option_key(option), pad_option_get(cfg, option) ? 1 : 0);
    }
    fprintf(file, "\r\n[Bindings]\r\n");
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        char text[96];
        pad_bind_format(&cfg->bind[action], text, (int)sizeof(text));
        fprintf(file, "%s=%s\r\n", pad_action_key(action), text);
    }
    for (voc = 1; voc <= PAD_VOC_COUNT; voc++) {
        int header = 0;
        for (action = 0; action < PAD_ACT_COUNT; action++) {
            char text[96];
            if (!pad_profile_overrides(cfg, voc, action)) {
                continue;
            }
            if (!header) {
                fprintf(file, "\r\n[%s%s]\r\n", VOCATION_PREFIX, pad_voc_key(voc));
                header = 1;
            }
            pad_bind_format(pad_profile_bind(cfg, voc, action), text, (int)sizeof(text));
            fprintf(file, "%s=%s\r\n", pad_action_key(action), text);
        }
    }
    fclose(file);
    return 1;
}
