"""Integration tests for the command-line assembler and VM."""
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
