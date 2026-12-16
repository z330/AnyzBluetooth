# Needs OO_PS4_TOOLCHAIN (OpenOrbis), clang, and lld as LD.
TITLE      := AnyzBluetooth
VERSION    := 1.03
TITLE_ID   := ANBT00001
CONTENT_ID := IV0000-ANBT00001_00-ANYZBLUETOOTH000
TOOLCHAIN  := $(OO_PS4_TOOLCHAIN)
BIN        := $(TOOLCHAIN)/bin/linux
SFO        := $(BIN)/PkgTool.Core sfo_setentry sce_sys/param.sfo
LD         := ld.lld
CC         := clang
BUILD      := .build
LIBS       := -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceSystemService -lSceNet
CFLAGS     := -DAPP_VERSION='"$(VERSION)"' --target=x86_64-pc-freebsd12-elf -std=gnu11 -O2 -Wall -Wextra -Wno-unused-const-variable -fPIC -funwind-tables \
              -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include
PACKED     := eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png sce_module/libc.prx \
              sce_module/libSceFios2.prx assets/payload.bin

all: AnyzBluetooth.pkg

AnyzBluetooth.pkg: pkg.gp4
	$(BIN)/PkgTool.Core pkg_build $< .
	mv $(CONTENT_ID).pkg $@

pkg.gp4: $(PACKED)
	$(BIN)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$(PACKED)"

assets/payload.bin: ../payload/AnyzBluetooth.bin
	mkdir -p assets
	cp $< $@

sce_module/%.prx:
	mkdir -p sce_module
	cp $(TOOLCHAIN)/samples/graphics/sce_module/$*.prx $@

sce_sys/about/right.sprx:
	mkdir -p sce_sys/about
	cp $(TOOLCHAIN)/samples/graphics/sce_sys/about/right.sprx $@

sce_sys/param.sfo: Makefile
	mkdir -p sce_sys
	$(BIN)/PkgTool.Core sfo_new $@
	$(SFO) APP_TYPE --type Integer --maxsize 4 --value 1
	$(SFO) APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(SFO) ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(SFO) CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(SFO) CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(SFO) DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(SFO) SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(SFO) TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(SFO) TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(SFO) VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

$(BUILD)/%.o: src/%.c $(wildcard src/*.h) ../payload/src/anyzbt.h Makefile
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/ids.o: ../payload/src/ids.c ../payload/src/ids.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

eboot.bin: $(BUILD)/main.o $(BUILD)/ui.o $(BUILD)/ids.o
	$(LD) $^ -o $(BUILD)/app.elf -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o
	$(BIN)/create-fself -in=$(BUILD)/app.elf -out=$(BUILD)/app.oelf --eboot $@ --paid 0x3800000000000011

clean:
	rm -rf $(BUILD) assets sce_module sce_sys/about sce_sys/param.sfo eboot.bin pkg.gp4 *.pkg
