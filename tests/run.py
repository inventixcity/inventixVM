"""Integration tests for the command-line assembler and VM."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
VM = ROOT / ("inventix.exe" if os.name == "nt" else "inventix")


class VmTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.work = Path(temp.name)

    def run_vm(self, source, *args, expected=0):
        program = self.work / "program.asm"
        program.write_text(source, encoding="ascii")
        result = subprocess.run([VM, *args, program], cwd=self.work, stdin=subprocess.DEVNULL,
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def test_budget_and_stats(self):
        stats = self.work / "stats.json"
        for source, budget, retired, reason, code in [
            ("JMP 0", "9", 9, "max_instr", 0), ("HLT", "0", 0, "max_instr", 0),
            ("NOP\nHLT", "2", 2, "hlt", 0), ("MOV AX, 0x4c07\nINT 0x21", "3", 2, "guest_exit", 7),
            ("DB 255", "4", 0, "illegal_instruction", 1),
        ]:
            with self.subTest(reason=reason, budget=budget):
                self.run_vm(source, "--jit", "--stats", stats, "--max-instr", budget, expected=code)
                data = json.loads(stats.read_text())
                self.assertEqual((data["retired_instructions"], data["exit_reason"], data["presents"]),
                                 (retired, reason, 0))
                self.assertGreaterEqual(data["wall_ms"], 0)

    def test_preload(self):
        payload = self.work / "payload"
        payload.write_bytes(b"\x05\x4c")
        self.run_vm("MOV AX, [0xfffe]\nINT 0x21", "--load", "0xfffe", payload, expected=5)
        for address in ["0xffff", "0x10000", "-1", "4x"]:
            self.run_vm("HLT", "--load", address, payload, expected=1)
        for budget in ["", "-1", "1x", str(2**64)]:
            self.run_vm("HLT", "--max-instr", budget, expected=1)

    def test_present(self):
        frames = self.work / "frames.bin"
        frames.write_bytes(b"prefix")
        self.run_vm("""MOV AX, 0x13
INT 0x10
MOV AX, 0xff05
MOV [0xA000], AX
MOV AX, 0x0100
INT 0x10
MOV AX, 7
MOV [0xAFFF], AX
MOV AX, 0x0100
INT 0x10
HLT""", "--headless", "--frames", frames)
        first = bytes([5, 255]) + bytes(4094)
        self.assertEqual(frames.read_bytes(), b"prefix" + first + first[:-1] + b"\x07")


if __name__ == "__main__":
    unittest.main(verbosity=2)
