ARCH := $(shell uname -m)
CC := clang
C_STD := -std=c23
CFLAGS := $(C_STD) -O3 -Wall -Wextra -Wpedantic -Wconversion -fno-common
WASMFLAGS := --target=wasm32 -flto -nostdlib -mbulk-memory -Wl,--no-entry -Wl,--lto-O3
WASM_OUT_DIR := ../public/wasm
TO_WASM_SCRIPT := ./to_wasm.sh
USAGE := Usage: make pre TU=path/to/file.c
ALL_HEADER_FILES := $(shell find . -type f -name "*.h")
ALL_SRC_FILES := $(shell find . -type f -name "*.c")

ifeq ($(ARCH),x86_64)
	ASM_DIALECT := -masm=intel
else
	ASM_DIALECT :=
endif

include graphics/module.mk
include barcode/module.mk

INCLUDES := $(BARCODE_INCLUDES) $(GRAPHICS_INCLUDES)
CFLAGS += $(INCLUDES)

.PHONY: bar prebar asmbar graphics tidy qrtest

prebar:
	$(if $(TU),,$(error $(USAGE)))
	$(CC) -E -P $(C_STD) $(TU) $(INCLUDES)

asmbar:
	$(if $(TU),,$(error $(USAGE)))
	@echo "Architecture: $(ARCH)"
	$(CC) -S $(ASM_DIALECT) $(CFLAGS) $(TU) -o -

tidy:
	clang-format -i $(ALL_SRC_FILES) $(ALL_HEADER_FILES)
	clang-tidy --fix $(ALL_SRC_FILES) -- $(C_STD) $(INCLUDES)
