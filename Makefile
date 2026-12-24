CC ?= gcc
MINGW ?= i686-w64-mingw32-gcc
BUILD := build
DIST := dist

CFLAGS := -O2 -Wall -Wextra -std=c11
MINGW_CFLAGS := -O2 -Wall -Wextra -std=c11 -DWINVER=0x0601 -D_WIN32_WINNT=0x0601
MINGW_LDFLAGS := -static-libgcc -Wl,--kill-at

.PHONY: all test windows clean

all: test windows

test: $(BUILD)/test_padbind
	$(BUILD)/test_padbind

$(BUILD)/test_padbind: tests/test_padbind.c src/padbind.c src/config.c src/padbind.h src/config.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_padbind.c src/padbind.c src/config.c

windows: $(DIST)/xinput1_3.dll $(DIST)/DDOPadBind.asi $(DIST)/DDOPadBind.exe $(DIST)/ddo_padbind.ini

$(DIST)/xinput1_3.dll: src/proxy.c src/runtime.c src/padbind.c src/config.c src/xinput1_3.def
	mkdir -p $(DIST)
	$(MINGW) $(MINGW_CFLAGS) -shared -o $@ src/proxy.c src/runtime.c src/padbind.c src/config.c src/xinput1_3.def $(MINGW_LDFLAGS)

$(DIST)/DDOPadBind.asi: src/asi.c src/runtime.c src/padbind.c src/config.c
	mkdir -p $(DIST)
	$(MINGW) $(MINGW_CFLAGS) -shared -o $@ src/asi.c src/runtime.c src/padbind.c src/config.c $(MINGW_LDFLAGS)

$(DIST)/DDOPadBind.exe: src/configurator.c src/padbind.c src/config.c
	mkdir -p $(DIST)
	$(MINGW) $(MINGW_CFLAGS) -mwindows -o $@ src/configurator.c src/padbind.c src/config.c $(MINGW_LDFLAGS) -lgdi32 -luser32

$(DIST)/ddo_padbind.ini: src/config.c src/padbind.c
	mkdir -p $(BUILD) $(DIST)
	$(CC) $(CFLAGS) -o $(BUILD)/write_default_ini tools/write_default_ini.c src/padbind.c src/config.c
	$(BUILD)/write_default_ini $(DIST)/ddo_padbind.ini

clean:
	rm -rf $(BUILD) $(DIST)
