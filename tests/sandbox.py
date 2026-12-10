"""Tests for the sandbox runner.

Usage: sandbox.py RUNNER...  where RUNNER is the command that starts the
sandbox, e.g. build/sandbox or wasmtime run build/wasi/sandbox.wasm.
Arguments for the sandbox itself are appended to it.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
RUNNER = []
FRAME_SIZE = 4096
MAX_SOURCE = 16384
DEFAULT_BUDGET = 10_000_000


def wasm_imports(path):
    """Returns (module, name) for every function a WebAssembly binary imports."""
    data = Path(path).read_bytes()

    def leb(pos):
        value = shift = 0
        while True:
            byte = data[pos]
            pos += 1
            value |= (byte & 0x7F) << shift
            shift += 7
            if byte < 0x80:
                return value, pos

    def name(pos):
        length, pos = leb(pos)
        return data[pos:pos + length].decode("utf-8"), pos + length

    imports = []
    pos = 8
    while pos < len(data):
        section = data[pos]
        size, pos = leb(pos + 1)
        end = pos + size
        if section == 2:
            count, cur = leb(pos)
            for _ in range(count):
                module, cur = name(cur)
                field, cur = name(cur)
                kind = data[cur]
                if kind != 0:
                    raise ValueError(f"unexpected import kind {kind} for {module}.{field}")
                _, cur = leb(cur + 1)
                imports.append((module, field))
        pos = end
    return imports


class SandboxTests(unittest.TestCase):
    def run_sandbox(self, source, *args, expected="ok"):
        data = source if isinstance(source, bytes) else source.encode("ascii")
        with tempfile.TemporaryDirectory() as work:
            result = subprocess.run([*RUNNER, *args], input=data, cwd=work,
                                    capture_output=True, timeout=120)
            leftovers = list(Path(work).iterdir())
        self.assertEqual(leftovers, [], "the sandbox created files")
        out = result.stdout
        self.assertGreater(len(out), FRAME_SIZE, result.stderr.decode(errors="replace"))
        frame, line = out[:FRAME_SIZE], out[FRAME_SIZE:]
        self.assertTrue(line.endswith(b"\n"), line)
        self.assertEqual(line.count(b"\n"), 1, line)
        line.decode("ascii")
        status = json.loads(line)
        self.assertEqual(status["status"], expected, status)
        self.assertEqual(result.returncode, 0 if expected == "ok" else 1, status)
        return frame, status

    def test_normal_program(self):
        frame, status = self.run_sandbox("""MOV AX, 0x0013
INT 0x10
MOV AX, 0x0e68
INT 0x10
MOV AX, 0x0e69
INT 0x10
MOV BX, 0xa000
MOV AX, 0x00e0
STBA
MOV AX, 0x0101
INT 0x10
HLT""")
        self.assertEqual(status["exit_reason"], "hlt")
        self.assertEqual(status["exit_code"], 0)
        self.assertEqual(status["retired"], 12)
        self.assertEqual(status["presents"], 1)
        self.assertEqual(status["output"], "hi")
        self.assertFalse(status["output_truncated"])
        self.assertEqual(frame, b"\xe0" + bytes(FRAME_SIZE - 1))

    def test_field_matches_golden_frame(self):
        source = (ROOT / "examples" / "field.asm").read_text(encoding="ascii")
        frame, status = self.run_sandbox(source, "--field")
        golden = (ROOT / "tests" / "fixtures" / "field.sha256").read_text().split()[0]
        self.assertEqual(hashlib.sha256(frame).hexdigest(), golden)
        self.assertEqual(status["presents"], 1)
        # Without the preload the field is blank, so the frame differs.
        frame, _ = self.run_sandbox(source)
        self.assertNotEqual(hashlib.sha256(frame).hexdigest(), golden)

    def test_guest_exit_code(self):
        _, status = self.run_sandbox("MOV AX, 0x4c07\nINT 0x21")
        self.assertEqual(status["exit_reason"], "guest_exit")
        self.assertEqual(status["exit_code"], 7)
        self.assertEqual(status["output"], "")

    def test_infinite_loop_hits_budget(self):
        frame, status = self.run_sandbox("loop: JMP loop", expected="budget_exceeded")
        self.assertEqual(status["exit_reason"], "max_instr")
        self.assertEqual(status["retired"], DEFAULT_BUDGET)
        self.assertEqual(frame, bytes(FRAME_SIZE))
        _, status = self.run_sandbox("loop: JMP loop", "--max-instr", "1000",
                                     expected="budget_exceeded")
        self.assertEqual(status["retired"], 1000)

    def test_budget_cannot_be_raised_past_limit(self):
        for value in ["100000001", "0", "-5", "1e6", ""]:
            with self.subTest(value=value):
                _, status = self.run_sandbox("HLT", "--max-instr", value, expected="usage_error")
                self.assertEqual(status["retired"], 0)
        self.run_sandbox("HLT", "--max-instr", "100000000")
        self.run_sandbox("HLT", "--bogus", expected="usage_error")

    def test_oversized_input(self):
        fits = ";" * (MAX_SOURCE - 4) + "\nHLT"
        self.assertEqual(len(fits), MAX_SOURCE)
        self.run_sandbox(fits)
        frame, status = self.run_sandbox(fits + "\n", expected="input_too_large")
        self.assertEqual(frame, bytes(FRAME_SIZE))
        self.assertEqual(status["retired"], 0)
        self.run_sandbox("NOP\n" * 100_000, expected="input_too_large")

    def test_assembly_error(self):
        _, status = self.run_sandbox("NOP\nNOP\nNOPE\nHLT", expected="assembly_error")
        self.assertEqual(status["error_line"], 3)
        self.assertEqual(status["retired"], 0)
        _, status = self.run_sandbox(b"NOP\nHLT\x00\nrubbish", expected="assembly_error")
        self.assertEqual(status["error_line"], 2)

    def test_file_calls_are_denied(self):
        _, status = self.run_sandbox("""JMP start
name: DB "secret.txt", 0
start: MOV DX, name
MOV AX, 0x3d00
INT 0x21
CMP AX, 5
JNE fail
MOV AX, 0x3c00
INT 0x21
MOV BX, 0
MOV CX, 4
MOV DX, name
MOV AX, 0x4000
INT 0x21
MOV DX, denied
MOV AX, 0x0900
INT 0x21
HLT
denied: DB "denied", 0
fail: MOV AX, 0x4c01
INT 0x21""")
        self.assertEqual(status["output"], "denied")
        # Open and write are refused; 0x3C is not a file call in this VM.
        self.assertEqual(status["denied_file_calls"], 2)

    def test_faults(self):
        _, status = self.run_sandbox("DB 0xee", expected="fault")
        self.assertEqual(status["exit_reason"], "illegal_instruction")
        _, status = self.run_sandbox("", expected="fault")
        self.assertEqual(status["retired"], 0)

    def test_keyboard_read_ends_run(self):
        _, status = self.run_sandbox("MOV AX, 0\nINT 0x16\nHLT", expected="no_input")
        self.assertEqual(status["exit_reason"], "interrupted")

    def test_output_is_capped_and_escaped(self):
        _, status = self.run_sandbox("""MOV AX, 0
loop: PUSH AX
MOV AX, 0x0e41
INT 0x10
POP AX
ADD 1
CMP AX, 2000
JNE loop
HLT""")
        self.assertEqual(status["output"], "A" * 1024)
        self.assertTrue(status["output_truncated"])
        _, status = self.run_sandbox(r"""JMP start
text: DB 34, 92, 10, 1, 200, "ok", 0
start: MOV DX, text
MOV AX, 0x0900
INT 0x21
HLT""")
        self.assertEqual(status["output"], '"\\\n\x01\xc8ok')

    def test_module_imports_no_host_access(self):
        modules = [a for a in RUNNER if a.endswith(".wasm")]
        if not modules:
            self.skipTest("the runner is not a WebAssembly module")
        allowed = {"args_get", "args_sizes_get", "fd_close", "fd_fdstat_get", "fd_prestat_get",
                   "fd_prestat_dir_name", "fd_read", "fd_seek", "fd_write", "proc_exit"}
        imports = wasm_imports(modules[0])
        self.assertTrue(imports)
        for module, field in imports:
            self.assertEqual(module, "wasi_snapshot_preview1")
            # No path_open, clocks, environment, randomness or sockets.
            self.assertIn(field, allowed)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    # Each run starts in an empty directory, so make file paths absolute.
    RUNNER = [str(Path(a).resolve()) if Path(a).is_file() else a for a in sys.argv[1:]]
    unittest.main(argv=sys.argv[:1], verbosity=2)
