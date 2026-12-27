CC ?= gcc
MINGW ?= i686-w64-mingw32-gcc
BUILD := build
DIST := dist/lite
FULL := dist/full
LITE_ZIP := dist/DDOPadBind-lite.zip
FULL_ZIP := dist/DDOPadBind.zip

CFLAGS := -O2 -Wall -Wextra -std=c11
MINGW_CFLAGS := -O2 -Wall -Wextra -std=c11 -DWINVER=0x0601 -D_WIN32_WINNT=0x0601
MINGW_LDFLAGS := -static-libgcc -Wl,--kill-at
LITE_CFLAGS := $(MINGW_CFLAGS) -DPADBIND_LITE

CORE := src/padbind.c src/config.c src/keytable.c src/capture.c src/inputsplit.c src/codesig.c src/menutable.c src/x86stub.c
HOOK_BASE := src/runtime.c src/gamehook.c src/inputhook.c src/codepatch.c
HOOK := $(HOOK_BASE) src/ingamemenu.c
ASI_HOOK := $(HOOK) src/padimports.c
FULL_HOOK := $(HOOK_BASE) src/padimports.c src/optionmenu.c src/buttonconfig.c src/actionhud.c
HOOK_HEADERS := src/ingamemenu.h src/capture.h src/gamehook.h src/codesig.h src/menutable.h src/x86stub.h src/optionmenu.h src/padimports.h src/buttonconfig.h src/codepatch.h src/runtime.h src/inputsplit.h

.PHONY: all test windows full dev linux lite clean

all: test windows full linux lite

test: $(BUILD)/test_padbind
	$(BUILD)/test_padbind

$(BUILD)/test_padbind: tests/test_padbind.c $(CORE) src/padbind.h src/config.h src/keytable.h src/capture.h src/inputsplit.h src/codesig.h src/menutable.h src/x86stub.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_padbind.c $(CORE)

windows: $(DIST)/xinput1_3.dll $(DIST)/DDOPadBind.asi $(DIST)/DDOPadBind.exe $(DIST)/ddo_padbind.ini

linux: $(DIST)/ddo-padbind $(DIST)/ddo_padbind.ini

$(DIST)/ddo-padbind: src/configurator_linux.c src/padbind.c src/config.c src/padbind.h src/config.h
	mkdir -p $(DIST)
	$(CC) $(CFLAGS) -o $@ src/configurator_linux.c src/padbind.c src/config.c

$(DIST)/xinput1_3.dll: src/proxy.c $(HOOK) $(CORE) src/xinput1_3.def $(HOOK_HEADERS)
	mkdir -p $(DIST)
	$(MINGW) $(LITE_CFLAGS) -shared -o $@ src/proxy.c $(HOOK) $(CORE) src/xinput1_3.def $(MINGW_LDFLAGS) -ld3d9 -lgdi32 -luser32

$(DIST)/DDOPadBind.asi: src/asi.c $(ASI_HOOK) $(CORE) $(HOOK_HEADERS)
	mkdir -p $(DIST)
	$(MINGW) $(LITE_CFLAGS) -shared -o $@ src/asi.c $(ASI_HOOK) $(CORE) $(MINGW_LDFLAGS) -ld3d9 -lgdi32 -luser32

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

full: $(FULL_ZIP) $(FULL)/DDOPadBind-dev.dll

# Link this into the game folder next to version.dll to test a build without
# rebuilding the launcher mod; version.dll prefers it over its built-in copy.
dev: $(FULL)/DDOPadBind-dev.dll

$(FULL)/DDOPadBind-dev.dll: src/devaddon.c $(FULL_HOOK) $(CORE) $(HOOK_HEADERS)
	mkdir -p $(FULL)
	$(MINGW) $(MINGW_CFLAGS) -shared -o $@ src/devaddon.c $(FULL_HOOK) $(CORE) $(MINGW_LDFLAGS) -luser32

# Takes the place of Revival's version.dll, the only loader beside DDO.exe
# that a launcher mod can replace.
$(FULL)/version.dll: src/versiondll.c $(FULL_HOOK) $(CORE) src/version.def $(HOOK_HEADERS)
	mkdir -p $(FULL)
	$(MINGW) $(MINGW_CFLAGS) -shared -o $@ src/versiondll.c $(FULL_HOOK) $(CORE) src/version.def $(MINGW_LDFLAGS) -luser32

$(FULL)/manifest.json: packaging/manifest.json
	mkdir -p $(FULL)
	cp $< $@

# The launcher installs mod zips from manifest.json plus the files it names,
# and only replaces files the client already ships.
$(FULL_ZIP): $(FULL)/version.dll $(FULL)/manifest.json
	rm -rf $(BUILD)/full-zip $@
	mkdir -p $(BUILD)/full-zip/files
	cp $(FULL)/manifest.json $(BUILD)/full-zip/
	cp $(FULL)/version.dll $(BUILD)/full-zip/files/
	cd $(BUILD)/full-zip && zip -X -q -r ../../$@ manifest.json files

clean:
	rm -rf $(BUILD) $(DIST) $(FULL) $(LITE_ZIP) $(FULL_ZIP)
