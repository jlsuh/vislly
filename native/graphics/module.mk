GRAPHICS_DIR := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
GRAPHICS_SRC := $(GRAPHICS_DIR)/graphics.c
GRAPHICS_WASM := $(WASM_OUT_DIR)/graphics.wasm
GRAPHICS_INCLUDES := -I$(GRAPHICS_DIR)

graphics:
	@echo "Building $(GRAPHICS_WASM)"
	@mkdir -p $(dir $(GRAPHICS_WASM))
	$(CC) $(WASMFLAGS) $(CFLAGS) -Wl,--export-all -Wl,--import-memory -Wl,--strip-all -o $(GRAPHICS_WASM) $(GRAPHICS_SRC)
	@echo "Built: $(GRAPHICS_WASM)\n"
