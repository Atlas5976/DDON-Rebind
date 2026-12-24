#include "../src/config.h"

#include <stdio.h>

int main(int argc, char **argv) {
    PadConfig cfg;
    if (argc != 2) {
        fprintf(stderr, "usage: write_default_ini <path>\n");
        return 1;
    }
    pad_config_defaults(&cfg);
    if (!pad_config_save(argv[1], &cfg)) {
        fprintf(stderr, "could not write %s\n", argv[1]);
        return 1;
    }
    return 0;
}
