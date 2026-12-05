TARGET      := build/ps4guard_boot.prx
TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
BUILD_DIR   := build

CC          := clang
LD          := ld.lld
CFLAGS      := --target=x86_64-pc-freebsd12-elf -fPIC -O2 -Wall -Wextra -funwind-tables -c \
               -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include
LDFLAGS     := -m elf_x86_64 -pie --export-dynamic --script $(TOOLCHAIN)/link.x -e _init --eh-frame-hdr \
               -L$(TOOLCHAIN)/lib -lGoldHEN_Hook -lSceLibcInternal -lkernel

.PHONY: all clean

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/main.o: main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $<

$(TARGET): $(BUILD_DIR)/main.o
	$(LD) $(BUILD_DIR)/main.o -o $(BUILD_DIR)/ps4guard_boot.elf $(LDFLAGS)
	$(TOOLCHAIN)/bin/linux/create-fself \
		-in=$(BUILD_DIR)/ps4guard_boot.elf \
		-out=$(BUILD_DIR)/ps4guard_boot.oelf \
		--lib=$@ \
		--paid 0x3800000000000011

clean:
	rm -rf $(BUILD_DIR)
