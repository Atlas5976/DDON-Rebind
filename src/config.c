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

static void apply_binding(PadConfig *cfg, unsigned char *seen, const char *key, const char *value, int pass) {
    int action = pad_action_from_key(key);
    PadBind bind;
    int canonical = action >= 0 && ieq_section(key, pad_action_key(action));
    if (action < 0 || !pad_bind_parse(value, &bind)) {
        return;
    }
    if (pass == 0 && canonical) {
        cfg->bind[action] = bind;
        seen[action] = 1;
    } else if (pass == 1 && !canonical && !seen[action]) {
        cfg->bind[action] = bind;
        seen[action] = 1;
    }
}

void pad_profiles_defaults(PadProfiles *profiles) {
    int job;
    memset(profiles, 0, sizeof(*profiles));
    profiles->profiles_enabled = 1;
    pad_config_defaults(&profiles->shared);
    for (job = 1; job <= PAD_JOB_COUNT; job++) {
        profiles->job[job] = profiles->shared;
    }
}

void pad_profiles_select(const PadProfiles *profiles, int job, PadConfig *cfg) {
    if (!profiles || !cfg) {
        return;
    }
    if (profiles->profiles_enabled && job >= 1 && job <= PAD_JOB_COUNT && profiles->have_job[job]) {
        *cfg = profiles->job[job];
    } else {
        *cfg = profiles->shared;
    }
    cfg->enabled = profiles->shared.enabled;
    cfg->trigger_threshold = profiles->shared.trigger_threshold;
}

int pad_profiles_load(const char *path, PadProfiles *profiles) {
    FILE *file;
    char line[256];
    char section[32];
    unsigned char seen_shared[PAD_ACT_COUNT];
    unsigned char seen_job[PAD_JOB_COUNT + 1][PAD_ACT_COUNT];
    int pass;
    int job;

    pad_profiles_defaults(profiles);
    file = fopen(path, "rb");
    if (!file) {
        return 0;
    }

    memset(seen_shared, 0, sizeof(seen_shared));
    memset(seen_job, 0, sizeof(seen_job));
    for (pass = 0; pass < 2; pass++) {
        rewind(file);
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
                    profiles->shared.enabled = parse_bool(eq + 1);
                } else if (ieq_section(line, "TriggerThreshold")) {
                    profiles->shared.trigger_threshold = atoi(eq + 1);
                } else if (ieq_section(line, "JobProfiles")) {
                    profiles->profiles_enabled = parse_bool(eq + 1);
                }
            } else if (ieq_section(section, "Bindings")) {
                apply_binding(&profiles->shared, seen_shared, line, eq + 1, pass);
            }
        }
    }

    for (job = 1; job <= PAD_JOB_COUNT; job++) {
        profiles->job[job] = profiles->shared;
    }
    for (pass = 0; pass < 2; pass++) {
        rewind(file);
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
                    job = pad_vocation_from_section(section);
                    if (job > 0) {
                        profiles->have_job[job] = 1;
                    }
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
            job = pad_vocation_from_section(section);
            if (job > 0) {
                profiles->have_job[job] = 1;
                apply_binding(&profiles->job[job], seen_job[job], line, eq + 1, pass);
            }
        }
    }

    for (job = 1; job <= PAD_JOB_COUNT; job++) {
        if (profiles->have_job[job]) {
            profiles->job[job].enabled = profiles->shared.enabled;
            profiles->job[job].trigger_threshold = profiles->shared.trigger_threshold;
        }
    }

    fclose(file);
    return 1;
}

static void write_bindings(FILE *file, const PadConfig *cfg) {
    int action;
    for (action = 0; action < PAD_ACT_COUNT; action++) {
        char text[96];
        pad_bind_format(&cfg->bind[action], text, (int)sizeof(text));
        fprintf(file, "%s=%s\r\n", pad_action_key(action), text);
    }
}

int pad_profiles_save(const char *path, const PadProfiles *profiles) {
    FILE *file = fopen(path, "wb");
    int job;
    if (!file || !profiles) {
        if (file) {
            fclose(file);
        }
        return 0;
    }
    fprintf(file, "; Dragon's Dogma Online action bindings\r\n");
    fprintf(file, "; Each line is one game action. Use a button, or a chord such as LB+X.\r\n");
    fprintf(file, "; Default restores the binding the game ships with. None unbinds it.\r\n");
    fprintf(file, "; A second binding can follow a bar, for example Jump=A|LB+A.\r\n");
    fprintf(file, "; A Job section stores that vocation's bindings and is used when JobProfiles is on.\r\n\r\n");
    fprintf(file, "[PadBind]\r\n");
    fprintf(file, "Enabled=%d\r\n", profiles->shared.enabled ? 1 : 0);
    fprintf(file, "TriggerThreshold=%d\r\n", profiles->shared.trigger_threshold);
    fprintf(file, "JobProfiles=%d\r\n", profiles->profiles_enabled ? 1 : 0);
    fprintf(file, "\r\n[Bindings]\r\n");
    write_bindings(file, &profiles->shared);
    for (job = 1; job <= PAD_JOB_COUNT; job++) {
        if (!profiles->have_job[job]) {
            continue;
        }
        fprintf(file, "\r\n[%s]\r\n", pad_vocation_section(job));
        write_bindings(file, &profiles->job[job]);
    }
    fclose(file);
    return 1;
}

int pad_config_load(const char *path, PadConfig *cfg) {
    PadProfiles profiles;
    if (!pad_profiles_load(path, &profiles)) {
        pad_config_defaults(cfg);
        return 0;
    }
    *cfg = profiles.shared;
    return 1;
}

int pad_config_save(const char *path, const PadConfig *cfg) {
    PadProfiles profiles;
    if (!cfg) {
        return 0;
    }
    if (!pad_profiles_load(path, &profiles)) {
        pad_profiles_defaults(&profiles);
    }
    profiles.shared.enabled = cfg->enabled;
    profiles.shared.trigger_threshold = cfg->trigger_threshold;
    memcpy(profiles.shared.bind, cfg->bind, sizeof(profiles.shared.bind));
    return pad_profiles_save(path, &profiles);
}
