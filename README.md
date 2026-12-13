# Inventix Virtual Machine

**Inventix** is a high-performance, feature-rich virtual machine simulating a custom 16-bit instruction set architecture. It is designed for systems programming education, architectural simulation, and embedded logic research. 

This project implements a complete computer architecture stack, from a custom bytecode processor and JIT compiler to a fully virtualized memory management unit (MMU) with paging.

![License](https://img.shields.io/badge/license-MIT-blue.svg)
![Version](https://img.shields.io/badge/version-1.0-green.svg)
![Build](https://img.shields.io/badge/build-passing-brightgreen.svg)

##  Key Features

###  Core Architecture
*   **16-bit CPU**: Custom CISC-like instruction set inspired by x86.
*   **Registers**: General purpose (AX, BX, CX, DX), Stack Pointer (SP), Instruction Pointer (IP), and Flags.
*   **Memory Management Unit (MMU)**: 
    *   **Level 5 Architecture**: Full virtual memory support.
    *   **Paging**: Single-level paging system with configurable Page Table Entries (PTEs).
    *   **Addressing**: 16-bit Virtual Address Space mapping to 20-bit Physical Address (1MB RAM).
    *   **Protection**: Hardware-level Read/Write/Execute permission enforcement.

###  Performance
*   **JIT Compiler**: Experimental Windows x64 backend for a subset of the instruction set. Other hosts use the interpreter.
    *   *Note: JIT is currently mutually exclusive with active Paging.*

###  Peripherals & System
*   **Virtual File System (VFS)**: POSIX-like file I/O operations (Open, Read, Write, Close) via interrupts.
*   **Graphics Unit (GPU)**: Memory-mapped video output supporting text and graphical modes (Mode 13h emulation).
*   **Interrupt System**: Software interrupts for system calls (`INT 0x21` DOS-like services, `INT 0x10` Video, `INT 0x16` Keyboard).

###  Developer Tools
*   **Integrated Assembler**: Built-in two-pass assembler supporting labels and `DB` data directives.
*   **Professional Shell**: Interactive REPL environment for coding, assembling, and managing VM state.
*   **Debugger**: Full-featured symbolic debugger with:
    *   Breakpoints (`b <addr>`)
    *   Memory Inspection (`m <addr>`)
    *   Single-step execution (`s`, `n`)
    *   Disassembly view

---

##  Building the Project

### Prerequisites
*   GCC Compiler (MinGW for Windows or standard GCC for Linux/macOS).
*   GNU Make. Windows uses MinGW-w64 and GDI. Linux and macOS use a POSIX clock and terminal input. The graphical window is available on Windows.

### Compilation
The project includes a `Makefile` for easy compilation.

```bash
# Build the project
make

# Clean build artifacts
make clean
```

### WebAssembly
`make wasm` builds the assembler and interpreter with Emscripten (tested with
emsdk 4.0.9) into `build/wasm/inventix.mjs` and `inventix.wasm`. The JIT, host
file access, the shell and the window are left out: file calls are denied and a
blocking keyboard read ends the run. `make test-wasm` runs `tests/wasm.mjs` with
Node, which renders `examples/field.asm` and checks it against the native golden
frame.

The module (`createInventix`) exports a small C API:

| Function | Purpose |
|----------|---------|
| `ivm_reset()` | Start a fresh VM (0, or -1 when out of memory) |
| `ivm_assemble(src)` | Assemble NUL-terminated source at 0; bytes written or -1 |
| `ivm_error_line()` | 1-based line of the last assembly error, or 0 |
| `ivm_load(addr, ptr, len)` | Copy bytes into memory, like `--load` (0 or -1) |
| `ivm_run(budget)` | Interpret up to `budget` instructions; 1 once stopped, else 0 |
| `ivm_step()` | Interpret one instruction |
| `ivm_reg(i)` | AX, BX, CX, DX, SP, IP, FLAGS for `i` = 0..6 |
| `ivm_framebuffer()` | Pointer to a 4096-byte copy of video memory at 0xA000 |
| `ivm_retired()`, `ivm_presents()` | Retired instructions and presented frames |
| `ivm_halted()`, `ivm_exit_reason()`, `ivm_exit_code()` | Why and how the run stopped |

### Browser playground
The playground at https://inventixcity.github.io/inventixVM/ runs programs on
the WebAssembly build: edit the assembly, then Assemble and run (or Ctrl+Enter),
Step one instruction, or Reset. It shows the 64x64 framebuffer, the registers
and flags, the instruction count and guest output. It opens `examples/field.asm`
with the moons frame from `tests/fixtures/field.bin` preloaded at `0x6000`, so
it draws the same golden frame as the native build. Edits are kept in the URL
hash, so Copy link shares the program.

`make site` copies `web/`, the module, `field.asm` and the moons frame into
`build/site`; serve that directory over HTTP to try it locally (for example
`python3 -m http.server -d build/site`). `make test-site` checks the bundle with
Node and in headless Chromium through Playwright (`npm install --no-save
playwright@1.63.0 && npx playwright install chromium`): the golden frame on the
canvas, the layout at 360 px, stepping, assembly errors and shared links. The
`pages` workflow deploys `build/site` from `main` and runs the same browser
tests against the deployed URL.

### Sandbox for untrusted programs
The native binary is not safe for programs from strangers: file calls reach the
host unless `--no-host-fs` is set, the JIT maps writable executable memory, and
the assembler runs before any budget applies. `sandbox/main.c` is a separate
entry point for that case. It reads at most 16 KiB of assembly from stdin,
assembles it at address 0, runs it under an instruction budget, and writes to
stdout exactly one 4096-byte frame (video memory at 0xA000 when the run ends,
all zeros if it never started) followed by one JSON status line. Nothing else
reaches stdout: guest text output is captured into the status line.

```bash
make wasi WASI_SDK=/path/to/wasi-sdk-25.0-x86_64-linux   # build/wasi/sandbox.wasm
wasmtime run build/wasi/sandbox.wasm < program.asm > result.bin
wasmtime run build/wasi/sandbox.wasm --field --max-instr 1000000 < examples/field.asm > field.bin
```

Run it exactly like this, without `--dir`, `--env` or network options, so the
module has no preopened directories, environment or sockets. Its only imports
are stdin/stdout, arguments and exit; it has no file, clock or random access
(the test suite checks the import list). Time is virtual: the guest timer at
0x0040 ticks every 16,000 instructions, so a run depends only on its input.
`make sandbox` builds the same runner natively as `build/sandbox` for testing.

Options: `--field` preloads the built-in classifier field
(`tests/fixtures/field.bin`) at 0x6000; `--max-instr N` lowers the budget from
the default 10,000,000 (at most 100,000,000).

| Status | Meaning (exit status 1 unless `ok`) |
|--------|---------|
| `ok` | The program ran `HLT` or exited with INT 21h AH=4Ch (exit status 0) |
| `budget_exceeded` | The instruction budget ran out |
| `fault` | Illegal instruction or memory fault; see `exit_reason` |
| `no_input` | The program waited for a key (INT 16h); there is no keyboard |
| `assembly_error` | The source did not assemble; `error_line` is 1-based |
| `input_too_large` | More than 16,384 bytes arrived on stdin; nothing ran |
| `usage_error` | Unknown option or a budget outside 1..100,000,000 |
| `input_error`, `out_of_memory` | stdin could not be read, or the VM could not be allocated |

The status line also carries `exit_reason` and `exit_code` from the VM,
`retired` instructions, `presents` (INT 10h AH=01h), `denied_file_calls` (file
interrupts, which always fail with AX=5 and E set), and `output` (the first
1024 bytes of guest console output, other control and non-ASCII bytes as
`\u00XX`) and `output_truncated`:

```json
{"status":"ok","exit_reason":"hlt","exit_code":0,"retired":3,"presents":0,"denied_file_calls":0,"error_line":0,"output":"A","output_truncated":false}
```

`make test-sandbox` runs `tests/sandbox.py` against the native build and
`make test-wasi` runs it under `wasmtime` (CI pins wasi-sdk 25.0 and wasmtime
29.0.1).

### Fuzzing

Two libFuzzer harnesses in `fuzz/` cover the code that sees untrusted
programs. `fuzz/assembler.c` assembles arbitrary bytes at three start
addresses. `fuzz/vm.c` runs its input as a program if it assembles, and
otherwise reads the bytes as choices for a generator that writes well-formed
programs (every instruction form, labels and jumps, data, and interrupts,
including `INT 0xFF`), then runs it the way the sandbox does with a budget of
4,096 instructions. Both are built with clang and ASan/UBSan:

```bash
make fuzz FUZZ_TIME=600        # each harness for 10 minutes
make fuzz-regressions          # replay saved crash inputs only
```

Seeds come from `examples/` and the programs in `tests/` (`fuzz/seeds.py`).
New corpus entries go to `build/fuzz/corpus/`, and crash inputs to
`build/fuzz/<harness>-crash-*`. Every fixed crash keeps its input in
`fuzz/regressions/` and a test in `tests/`. CI fuzzes each harness for two
minutes on every pull request.

---

##  Usage

The Inventix VM can be run in several modes:

### 1. Interactive Shell (Default)
Launch the VM without arguments to enter the Professional Shell.

```bash
./inventix
```

**Shell Commands:**
*   `.load <file>`: Load an assembly file.
*   `.run`: Assemble and run the loaded program.
*   `.debug`: Run the program in debug mode.
*   `.mem <addr>`: Dump memory contents.
*   `.jit on/off`: Toggle JIT acceleration.

### 2. Command Line Execution
Run an assembly file directly:

```bash
./inventix program.asm
```

### 3. CLI Flags

| Flag | Description |
|------|-------------|
| `-m`, `--mmu` | **Enable MMU**: Activates paging and virtual memory translation. |
| `-d`, `--debug` | **Debug Mode**: Starts execution paused in the debugger. |
| `--no-host-fs` | Deny guest VFS open, close, read and write (INT 0x21 functions 0x3D through 0x40). Each returns AX=5 and sets the E flag. Host-specified program, preload and output files remain available. |
| `--load ADDR FILE` | Copy one binary file to a decimal or hexadecimal guest address after assembly. The entire file must fit in 64 KiB. |
| `--max-instr N` | Stop after N retired instructions (zero stops before the first fetch). Budget exhaustion returns success. |
| `--stats FILE` | Write JSON with `retired_instructions`, `presents`, `exit_reason` and monotonic execution time `wall_ms` in milliseconds with microsecond resolution. |
| `--profile FILE` | Write JSON mapping every mnemonic to the number of times it retired, in alphabetical order. Opcodes that share a mnemonic, such as the `MOV` forms, share one count. The counts sum to `retired_instructions`. |
| `--headless` | Run with an in-memory display on any supported host. |
| `--frames FILE` | Append one raw 4096-byte RGB332 frame per explicit present in headless mode. |
| `-j`, `--jit` | **Enable JIT**: Activates the x64 Just-In-Time compiler. |

**Example: Running with MMU enabled**
```bash
./inventix -m kernel_test.asm
```

**Example: Debugging a script**
```bash
./inventix -d script.asm
```

---

A budget, stats file or profile selects the interpreter for exact accounting. A
completed `HLT` or guest exit counts as one instruction. An instruction that
faults does not retire, so it appears in neither count. Common exit reasons are `hlt`,
`guest_exit`, `max_instr` and `illegal_instruction`.

In graphics mode (`AX=0x0013`, `INT 0x10`), draw 64 rows of 64 RGB332
pixels at `0xA000..0xAFFF`. Set `AH=0x01` and call `INT 0x10` to
present immediately. Windowed programs also refresh on the hardware timer.
Only explicit presents append to the headless output, including when the
next instruction is `HLT`. A new run appends to an existing frame file.

## Render a classifier frame

Run once per checkpoint, using a fresh output path for a single image.

```sh
./inventix --headless --no-host-fs --load 0x6000 tests/fixtures/field.bin \
  --frames field.rgb --max-instr 50000000 --stats field.json examples/field.asm
```

Use a moons checkpoint such as `frame_00.bin` or `frame_int8.bin` in place of
the fixture. The first 4096 bytes are class-1 probabilities (0 through 255),
row-major from the top left. The next 256 bytes at `0x7000` are 64 records
of four bytes each: x, y, class label and flags. Coordinates range from 0 to 63.
Bit 0 marks a used slot. Training points are pluses, held-out points (bit 1)
are crosses, and prediction flips (bit 2) are amber. Bit 3 records a
misclassification and does not change the marker. The pale contour traces
the class-1 side of the threshold at 128. Each output byte packs red in
bits 7..5, green in 4..2 and blue in 1..0.

An optional 4096-byte mask may follow the records at `0x7100`. Every nonzero
cell is painted amber, under the point markers. To show where quantization
changed the decision, append the moons `flips.bin` to the INT8 frame and load
both at once:

```sh
cat out/frame_int8.bin out/flips.bin > int8-with-flips.bin
./inventix --headless --no-host-fs --load 0x6000 int8-with-flips.bin \
  --frames int8.rgb --stats int8.json examples/field.asm
```

The guest begins with a jump past the timer word at `0x0040` and the keyboard
byte at `0x0060`. Both locations can change during execution.

##  Assembly Language Reference

Inventix uses an Intel-like syntax.

**Data Movement**
```asm
MOV AX, 0x1234      ; Immediate to Register
PUSH AX             ; Copy a register through the stack
POP BX
MOV [0x1000], AX    ; Register to Memory (Direct)
MOV AX, [BX]        ; Memory to Register (Indirect)
LDBA                ; Zero-extend the byte at [BX] into AX, preserving flags
STBA                ; Store AL to [BX] (Special Op)
LDB AX, [BX+64]     ; Zero-extend the byte at BX + disp into AX, preserving flags
STB [BX+0xffff], AL ; Store AL to BX + disp; the address wraps at 0xFFFF
```

**Arithmetic & Logic**
```asm
ADD AX, 10
SUB AX, 2
MUL AX, 3           ; AX = AX * 3
CMP AX, 0
```

**Control Flow**
```asm
JMP label
JE  label           ; Jump if Equal (Zero Flag Set)
CALL function
RET
INT 0x21            ; System Call
```

**Directives**
```asm
label:              ; Define label
DB "Hello", 0       ; Define Bytes (String)
DB 0x0A             ; Define Byte (Number)
```

---

## 🔧 System Interrupts

| Interrupt | Function | Description |
|-----------|----------|-------------|
| `0x10` | Video | `AH=0x0E`: Teletype Output, `AH=0x00`: Set Video Mode |
| `0x16` | Keyboard | `AH=0x00`: Read Character to AL |
| `0x21` | System | DOS-compatible API (`AH=0x09` Print String, `AH=0x4C` Exit) |
