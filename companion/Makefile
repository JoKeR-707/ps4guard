TITLE       := PS4Guard
APP_VER     := 01.00
PKG_VER     := 1.0.0
TITLE_ID    := PSGD00001
CONTENT_ID  := IV0000-PSGD00001_00-PS4GUARDCOMP0001

TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
DEPS_INC    := $(PS4GUARD_DEPS_INCLUDE)
BUILD_DIR   := build
STAGE_DIR   := $(BUILD_DIR)/stage
OBJ_DIR     := $(BUILD_DIR)/obj

DAEMON_ELF  := ../daemon/build-ps4/ps4guard.stripped.elf
ELFLDR_BIN  := ../.env/toolchain/elfldr-src/elfldr.bin
PLUGIN_PRX  := ../plugin/build/ps4guard_boot.prx
UI_FONT_TTF := $(TOOLCHAIN)/samples/font/assets/fonts/Gontserrat-Regular.ttf
WEB_DIR     := ../web

CC          := clang
CXX         := clang++
LD          := ld.lld
PKGTOOL     := $(TOOLCHAIN)/bin/linux/PkgTool.Core
CREATE_FSELF := $(TOOLCHAIN)/bin/linux/create-fself
CREATE_GP4  := $(TOOLCHAIN)/bin/linux/create-gp4

COMMON_FLAGS := --target=x86_64-pc-freebsd12-elf -fPIC -O2 -Wall -Wextra -funwind-tables -c \
                -isysroot $(TOOLCHAIN) -isystem $(DEPS_INC) -Isrc -Ithird_party/qrcodegen
CFLAGS      := $(COMMON_FLAGS) -isystem $(TOOLCHAIN)/include
CXXFLAGS    := $(COMMON_FLAGS) -std=gnu++17 -D_POSIX_C_SOURCE=200809L -D_BSD_SOURCE \
               -isystem $(TOOLCHAIN)/include/c++/v1 -isystem $(TOOLCHAIN)/include
LIBS        := -lc -lc++ -lkernel -lSceVideoOut -lScePad -lSceNetCtl -lSceUserService \
               -lSceSystemService -lSceSysmodule -lSceFreeType -lGoldHEN_Hook
LDFLAGS     := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr \
               -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

CPP_SRCS    := src/main.cpp src/ui_fb.cpp src/installer.cpp src/ini_utils.cpp
C_SRCS      := third_party/qrcodegen/qrcodegen.c
OBJS        := $(OBJ_DIR)/main.o $(OBJ_DIR)/ui_fb.o $(OBJ_DIR)/installer.o \
               $(OBJ_DIR)/ini_utils.o $(OBJ_DIR)/qrcodegen.o

PKG_OUT     := $(BUILD_DIR)/$(TITLE_ID).pkg

.PHONY: all clean host-test

all: $(PKG_OUT)

$(OBJ_DIR) $(STAGE_DIR):
	mkdir -p $(OBJ_DIR) $(STAGE_DIR)/sce_sys/about $(STAGE_DIR)/sce_module $(STAGE_DIR)/assets/www $(STAGE_DIR)/assets/fonts

$(OBJ_DIR)/main.o: src/main.cpp src/installer.h src/ui_fb.h | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $<

$(OBJ_DIR)/ui_fb.o: src/ui_fb.cpp src/ui_fb.h src/font8x8.h src/installer.h | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $<

$(OBJ_DIR)/installer.o: src/installer.cpp src/installer.h src/ini_utils.h | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $<

$(OBJ_DIR)/ini_utils.o: src/ini_utils.cpp src/ini_utils.h | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $<

$(OBJ_DIR)/qrcodegen.o: third_party/qrcodegen/qrcodegen.c third_party/qrcodegen/qrcodegen.h | $(OBJ_DIR)
	$(CC) $(CFLAGS) -Wno-unused-function -o $@ $<

$(STAGE_DIR)/eboot.bin: $(OBJS) | $(STAGE_DIR)
	$(LD) $(OBJS) -o $(BUILD_DIR)/companion.elf $(LDFLAGS)
	$(CREATE_FSELF) -in=$(BUILD_DIR)/companion.elf -out=$(BUILD_DIR)/companion.oelf \
		--eboot "$@" --paid 0x3800000000000011

$(STAGE_DIR)/sce_sys/icon0.png: scripts/make_icon.py | $(STAGE_DIR)
	python3 scripts/make_icon.py $@

$(STAGE_DIR)/sce_sys/param.sfo: Makefile | $(STAGE_DIR)
	rm -f $@
	$(PKGTOOL) sfo_new $@
	$(PKGTOOL) sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(PKGTOOL) sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(APP_VER)'
	$(PKGTOOL) sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(PKGTOOL) sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(PKGTOOL) sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(PKGTOOL) sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(PKGTOOL) sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(PKGTOOL) sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(PKGTOOL) sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(PKGTOOL) sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(APP_VER)'

stage-assets: $(STAGE_DIR)/eboot.bin $(STAGE_DIR)/sce_sys/icon0.png $(STAGE_DIR)/sce_sys/param.sfo $(DAEMON_ELF) $(ELFLDR_BIN) $(PLUGIN_PRX)
	cp -f $(TOOLCHAIN)/samples/graphics/sce_sys/about/right.sprx $(STAGE_DIR)/sce_sys/about/right.sprx
	cp -f $(TOOLCHAIN)/samples/graphics/sce_module/libc.prx $(STAGE_DIR)/sce_module/libc.prx
	cp -f $(TOOLCHAIN)/samples/graphics/sce_module/libSceFios2.prx $(STAGE_DIR)/sce_module/libSceFios2.prx
	cp -f $(DAEMON_ELF) $(STAGE_DIR)/assets/ps4guard.elf
	cp -f $(ELFLDR_BIN) $(STAGE_DIR)/assets/elfldr.bin
	cp -f $(PLUGIN_PRX) $(STAGE_DIR)/assets/ps4guard_boot.prx
	cp -f $(UI_FONT_TTF) $(STAGE_DIR)/assets/fonts/ui.ttf
	cp -f $(WEB_DIR)/* $(STAGE_DIR)/assets/www/
	printf '{"version":"%s","title_id":"%s"}\n' '$(PKG_VER)' '$(TITLE_ID)' > $(STAGE_DIR)/assets/version.json

$(PKG_OUT): stage-assets
	cd $(STAGE_DIR) && \
	FILES=$$(find eboot.bin sce_sys sce_module assets -type f | sort | tr '\n' ' ') && \
	$(CREATE_GP4) -out pkg.gp4 --content-id=$(CONTENT_ID) --files "$$FILES" && \
	sed -i 's|<dir targ_name="misc" />|<dir targ_name="misc" />\n\t\t\t<dir targ_name="www" />|' pkg.gp4 && \
	$(PKGTOOL) pkg_build pkg.gp4 .. && \
	mv -f ../$(CONTENT_ID).pkg ../$(TITLE_ID).pkg

host-test:
	mkdir -p $(BUILD_DIR)
	clang++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -Isrc -isystem $(DEPS_INC) \
		tests/ini_utils_tests.cpp src/ini_utils.cpp -o $(BUILD_DIR)/ini_utils_tests
	./$(BUILD_DIR)/ini_utils_tests

clean:
	rm -rf $(BUILD_DIR)
