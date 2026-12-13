CC = gcc
CFLAGS = -O2 -std=c99 -Wall -Wextra
CPPFLAGS += -Iinclude

ifeq ($(OS),Windows_NT)
PYTHON = python
PLATFORM = src/platform_win32.c
LDLIBS += -lgdi32 -luser32
EXE = .exe
else
PYTHON = python3
HOST_OS := $(shell uname -s)
ifeq ($(filter Linux Darwin,$(HOST_OS)),)
$(error Unsupported host $(HOST_OS))
endif
PLATFORM = src/platform_posix.c
CPPFLAGS += -D_POSIX_C_SOURCE=200809L
endif

TARGET = inventix$(EXE)
SANDBOX = build/sandbox$(EXE)
SRC = $(filter-out src/platform_%.c,$(wildcard src/*.c)) $(PLATFORM)
OBJ = $(SRC:.c=.o)

.PHONY: all clean test wasm test-wasm site test-site sandbox test-sandbox wasi test-wasi \
        fuzz-build fuzz fuzz-regressions
all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

test: $(TARGET) $(SANDBOX)
	$(PYTHON) tests/run.py
	$(PYTHON) tests/sandbox.py $(SANDBOX)

# Sandbox runner for untrusted programs (sandbox/main.c): assembler and
# interpreter only, with sandbox/host.c in place of every host service.
SANDBOX_CORE = $(addprefix src/,assembler.c graphics.c instructions.c interrupts.c mmu.c utils.c vm.c)
SANDBOX_SRC = $(SANDBOX_CORE) sandbox/main.c sandbox/host.c
SANDBOX_FIELD = build/gen/sandbox_field.h

sandbox: $(SANDBOX)

$(SANDBOX_FIELD): tests/fixtures/field.bin sandbox/bin2c.py
	mkdir -p $(dir $@)
	$(PYTHON) sandbox/bin2c.py tests/fixtures/field.bin sandbox_field $@

$(SANDBOX): $(SANDBOX_SRC) $(SANDBOX_FIELD) $(wildcard include/*.h)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DINVENTIX_NO_JIT -I$(dir $(SANDBOX_FIELD)) $(LDFLAGS) \
		-o $@ $(SANDBOX_SRC)

test-sandbox: $(SANDBOX)
	$(PYTHON) tests/sandbox.py $(SANDBOX)

# The sandbox as a WASI module, built with wasi-sdk and run under wasmtime
# with no preopened directories, environment or network.
WASI_SDK = /opt/wasi-sdk
WASI_CC = $(WASI_SDK)/bin/clang --sysroot=$(WASI_SDK)/share/wasi-sysroot --target=wasm32-wasip1
WASI_OUT = build/wasi/sandbox.wasm
WASI_FLAGS = -O2 -std=c99 -Wall -Wextra -Iinclude -I$(dir $(SANDBOX_FIELD)) -DINVENTIX_NO_JIT
WASMTIME = wasmtime

wasi: $(WASI_OUT)

$(WASI_OUT): $(SANDBOX_SRC) $(SANDBOX_FIELD) $(wildcard include/*.h)
	mkdir -p $(dir $@)
	$(WASI_CC) $(WASI_FLAGS) -o $@ $(SANDBOX_SRC)

test-wasi: $(WASI_OUT)
	$(PYTHON) tests/sandbox.py $(WASMTIME) run $(WASI_OUT)

# WebAssembly build: assembler and interpreter only. No JIT, host files,
# shell or window; wasm/host.c supplies those services.
EMCC = emcc
NODE = node
WASM_OUT = build/wasm/inventix.mjs
WASM_SRC = $(addprefix src/,assembler.c graphics.c instructions.c interrupts.c mmu.c utils.c vm.c) \
           wasm/api.c wasm/host.c
WASM_FUNCS = ivm_reset ivm_assemble ivm_error_line ivm_load ivm_run ivm_step ivm_halted \
             ivm_exit_code ivm_exit_reason ivm_reg ivm_retired ivm_presents ivm_framebuffer \
             malloc free
comma := ,
empty :=
space := $(empty) $(empty)
WASM_EXPORTS = $(subst $(space),$(comma),$(strip $(addprefix _,$(WASM_FUNCS))))
WASM_FLAGS = -O2 -std=c99 -Wall -Wextra -Iinclude -D_POSIX_C_SOURCE=200809L -DINVENTIX_NO_JIT \
             -sMODULARIZE -sEXPORT_ES6 -sEXPORT_NAME=createInventix -sENVIRONMENT=web,node \
             -sALLOW_MEMORY_GROWTH -sFILESYSTEM=0 -sEXPORTED_FUNCTIONS=$(WASM_EXPORTS) \
             -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString,stringToNewUTF8

wasm: $(WASM_OUT)

$(WASM_OUT): $(WASM_SRC) $(wildcard include/*.h)
	mkdir -p $(dir $@)
	$(EMCC) $(WASM_FLAGS) $(WASM_SRC) -o $@

test-wasm: $(WASM_OUT)
	$(NODE) tests/wasm.mjs

# Browser playground: the static files in web/, the WebAssembly build and
# the default program with its moons frame, ready to serve from build/site.
SITE_DIR = build/site
site: $(WASM_OUT)
	rm -rf $(SITE_DIR)
	mkdir -p $(SITE_DIR)
	cp web/index.html web/style.css web/app.js web/playground.js $(SITE_DIR)/
	cp $(WASM_OUT) $(WASM_OUT:.mjs=.wasm) $(SITE_DIR)/
	cp examples/field.asm tests/fixtures/field.bin $(SITE_DIR)/

# Loads build/site (or SITE_URL) in headless Chromium through Playwright.
test-site: site
	$(NODE) tests/site.mjs

# libFuzzer harnesses (clang only): fuzz/assembler.c feeds source text to
# the assembler, fuzz/vm.c runs programs with a small instruction budget.
# `make fuzz` runs each for FUZZ_TIME seconds, starting from seeds taken
# from examples/ and the test programs plus whatever earlier runs found.
FUZZ_CC = clang
FUZZ_FLAGS = -g -O1 -std=c99 -Wall -Wextra -DINVENTIX_NO_JIT \
             -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all
FUZZ_SRC = $(SANDBOX_CORE) sandbox/host.c
FUZZ_TARGETS = assembler vm
FUZZ_BINS = $(addprefix build/fuzz/,$(FUZZ_TARGETS))
FUZZ_TIME = 60

fuzz-build: $(FUZZ_BINS)

build/fuzz/%: fuzz/%.c $(FUZZ_SRC) $(wildcard include/*.h)
	mkdir -p $(dir $@)
	$(FUZZ_CC) $(CPPFLAGS) $(FUZZ_FLAGS) -o $@ $< $(FUZZ_SRC)

build/fuzz/seeds: fuzz/seeds.py $(wildcard examples/*.asm *.asm tests/*.py)
	rm -rf $@
	$(PYTHON) fuzz/seeds.py $@

fuzz: $(FUZZ_BINS) build/fuzz/seeds fuzz-regressions
	for t in $(FUZZ_TARGETS); do \
		mkdir -p build/fuzz/corpus/$$t && \
		build/fuzz/$$t -max_total_time=$(FUZZ_TIME) -timeout=10 \
			-dict=fuzz/asm.dict -close_fd_mask=3 -artifact_prefix=build/fuzz/$$t- \
			build/fuzz/corpus/$$t build/fuzz/seeds $(sort $(dir $(FUZZ_REGRESSIONS))) || exit 1; \
	done

# Replays every saved crash input through both harnesses.
FUZZ_REGRESSIONS = $(wildcard fuzz/regressions/*)
fuzz-regressions: $(FUZZ_BINS)
	$(if $(FUZZ_REGRESSIONS),for t in $(FUZZ_TARGETS); do build/fuzz/$$t $(FUZZ_REGRESSIONS) || exit 1; done)

-include $(OBJ:.o=.d)

clean:
	$(RM) src/*.o src/*.d inventix inventix.exe
	$(RM) -r build
