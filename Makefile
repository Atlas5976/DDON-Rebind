CC ?= gcc
MINGW ?= i686-w64-mingw32-gcc
BUILD := build
DIST := dist/lite
LITE_ZIP := dist/DDOPadBind-lite.zip

CFLAGS := -O2 -Wall -Wextra -std=c11
MINGW_CFLAGS := -O2 -Wall -Wextra -std=c11 -DWINVER=0x0601 -D_WIN32_WINNT=0x0601
MINGW_LDFLAGS := -static-libgcc -Wl,--kill-at

CORE := src/padbind.c src/config.c src/keytable.c src/capture.c src/inputsplit.c src/codesig.c
HOOK := src/runtime.c src/gamehook.c src/ingamemenu.c src/inputhook.c

.PHONY: all test windows linux lite clean

all: test windows linux lite

test: $(BUILD)/test_padbind
	$(BUILD)/test_padbind

$(BUILD)/test_padbind: tests/test_padbind.c $(CORE) src/padbind.h src/config.h src/keytable.h src/capture.h src/inputsplit.h src/codesig.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_padbind.c $(CORE)

windows: $(DIST)/xinput1_3.dll $(DIST)/DDOPadBind.asi $(DIST)/DDOPadBind.exe $(DIST)/ddo_padbind.ini

linux: $(DIST)/ddo-padbind $(DIST)/ddo_padbind.ini

$(DIST)/ddo-padbind: src/configurator_linux.c src/padbind.c src/config.c src/padbind.h src/config.h
	mkdir -p $(DIST)
	$(CC) $(CFLAGS) -o $@ src/configurator_linux.c src/padbind.c src/config.c

$(DIST)/xinput1_3.dll: src/proxy.c $(HOOK) $(CORE) src/xinput1_3.def src/ingamemenu.h src/capture.h
	mkdir -p $(DIST)
	$(MINGW) $(MINGW_CFLAGS) -shared -o $@ src/proxy.c $(HOOK) $(CORE) src/xinput1_3.def $(MINGW_LDFLAGS) -ld3d9 -lgdi32 -luser32

$(DIST)/DDOPadBind.asi: src/asi.c $(HOOK) $(CORE) src/ingamemenu.h src/capture.h
	mkdir -p $(DIST)
	$(MINGW) $(MINGW_CFLAGS) -shared -o $@ src/asi.c $(HOOK) $(CORE) $(MINGW_LDFLAGS) -ld3d9 -lgdi32 -luser32

$(DIST)/DDOPadBind.exe: src/configurator.c src/padbind.c src/config.c
	mkdir -p $(DIST)
	$(MINGW) $(MINGW_CFLAGS) -mwindows -o $@ src/configurator.c src/padbind.c src/config.c $(MINGW_LDFLAGS) -lgdi32 -luser32

$(DIST)/ddo_padbind.ini: src/config.c src/padbind.c
	mkdir -p $(BUILD) $(DIST)
	$(CC) $(CFLAGS) -o $(BUILD)/write_default_ini tools/write_default_ini.c src/padbind.c src/config.c
	$(BUILD)/write_default_ini $(DIST)/ddo_padbind.ini

lite: $(LITE_ZIP)

$(LITE_ZIP): $(DIST)/xinput1_3.dll $(DIST)/DDOPadBind.asi $(DIST)/DDOPadBind.exe $(DIST)/ddo_padbind.ini
	rm -f $@
	cd $(DIST) && zip -X -q ../$(notdir $@) xinput1_3.dll DDOPadBind.asi DDOPadBind.exe ddo_padbind.ini

clean:
	rm -rf $(BUILD) $(DIST) $(LITE_ZIP)
