CC := clang
LD := $(shell command -v ld.lld || echo ld -m elf_x86_64)
BUILD := .build
CFLAGS := -target x86_64-pc-freebsd12-elf -std=c11 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fPIC -mno-red-zone

all: AnyzBluetooth.bin AnyzBluetooth-stop.bin AnyzBluetooth-probe.bin AnyzBluetooth-install.bin

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.c $(wildcard src/*.h) | $(BUILD)
	$(CC) $(CFLAGS) -Wno-unused-function -c $< -o $@

$(BUILD)/main.elf: $(BUILD)/main.o $(BUILD)/xbox.o $(BUILD)/dualsense.o $(BUILD)/decode.o $(BUILD)/ids.o src/payload.ld
	$(LD) -nostdlib -static -T src/payload.ld $(BUILD)/main.o $(BUILD)/xbox.o $(BUILD)/dualsense.o $(BUILD)/decode.o $(BUILD)/ids.o -o $@

$(BUILD)/stop.elf: $(BUILD)/stop.o src/payload.ld
	$(LD) -nostdlib -static -T src/payload.ld $(BUILD)/stop.o -o $@

AnyzBluetooth.bin: $(BUILD)/main.elf
	objcopy -O binary $< $@
	truncate -s "%16384" $@

AnyzBluetooth-stop.bin: $(BUILD)/stop.elf
	objcopy -O binary $< $@
	truncate -s "%16384" $@

$(BUILD)/probe.elf: $(BUILD)/probe.o src/payload.ld
	$(LD) -nostdlib -static -T src/payload.ld $(BUILD)/probe.o -o $@

AnyzBluetooth-probe.bin: $(BUILD)/probe.elf
	objcopy -O binary $< $@
	truncate -s "%16384" $@

$(BUILD)/install.elf: $(BUILD)/install.o src/payload.ld
	$(LD) -nostdlib -static -T src/payload.ld $(BUILD)/install.o -o $@

AnyzBluetooth-install.bin: $(BUILD)/install.elf
	objcopy -O binary $< $@
	truncate -s "%16384" $@

clean:
	rm -rf $(BUILD)
