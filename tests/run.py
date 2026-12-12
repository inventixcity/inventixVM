"""Integration tests for the command-line assembler and VM."""
import hashlib
import json
import os
from pathlib import Path
import re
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

    def test_labels_and_db(self):
        source = """JMP start
msg: DB "a;:b", 10, 0 ; comment: 27
start: MOV DX, msg
MOV AX, 0x0900
INT 0x21
HLT"""
        self.assertIn("a;:b\n", self.run_vm(source).stdout)

    def test_assembly_errors(self):
        for source in ["NOPE", "JMP missing", "a: NOP\na: HLT", "MOV ZZ, 0",
                       "MOV AX, BX", "DB 256", 'DB "unfinished', "CMP AX,",
                       "MOV AX, [BX + ]", "HLT extra", "DB 1 rubbish", "MOV AX, 1foo",
                       'DB "' + "a" * 65537 + '"']:
            with self.subTest(source=source[:32]):
                self.assertIn("Assembly error on line", self.run_vm(source, expected=1).stderr)

    def test_indirect_byte_load(self):
        source = """MOV AX, 0xffff
MOV BX, 0xffff
STBA
CMP AX, 0xffff
LDBA
JNE fail
CMP AX, 255
JNE fail
HLT
fail: MOV AX, 0x4c01
INT 0x21"""
        for options in [[], ["--mmu"], ["--jit"]]:
            self.run_vm(source, *options)
        program = self.work / "debug.asm"
        program.write_text("LDBA\nHLT")
        r = subprocess.run([VM, "--debug", program], input="q\n", capture_output=True,
                           text=True, timeout=5)
        self.assertIn("> 0000: LDBA", r.stdout)

    def test_displaced_byte_access(self):
        # BX + disp wraps at 0xFFFF in both directions. The STB lands on the
        # opcode at 0 and leaves the 0xff after it, so AH was not stored.
        source = """MOV BX, 0xffff
MOV AX, 0x12ab
STB [BX+1], AL
MOV AX, [0]
CMP AX, 0xffab
JNE fail
MOV BX, 2
MOV AX, 0x3456
STB [BX+0xfffd], AL
MOV BX, 0
LDB AX, [BX+0xffff]
CMP AX, 0x56
JNE fail
MOV AX, 0xffff
CMP AX, 0xffff
MOV BX, data
LDB AX, [BX + 1]
JNE fail
CMP AX, 0xfe
JNE fail
MOV BX, data
ADD AX, 0
LDB AX, [BX]
JE fail
CMP AX, 0xc8
JNE fail
MOV BX, data
LDB AX, [BX-1]
HLT
fail: MOV AX, 0x4c01
INT 0x21
data: DB 0xc8, 0xfe"""
        for options in [[], ["--mmu"], ["--jit"]]:
            with self.subTest(options=options):
                self.run_vm(source.replace("LDB AX, [BX-1]\n", ""), *options)
        self.assertIn("Assembly error on line 28", self.run_vm(source, expected=1).stderr)
        for bad in ["LDB AL, [BX]", "LDB AX, [SP+1]", "LDB AX, [0x10]", "LDB AX, BX",
                    "STB [BX], AX", "STB [SP], AL", "STB [BX+]", "STB AL, [BX]"]:
            with self.subTest(source=bad):
                self.assertIn("Assembly error on line", self.run_vm(bad, expected=1).stderr)
        program = self.work / "debug.asm"
        program.write_text("LDB AX, [BX+0xffff]\nSTB [BX+64], AL\nHLT")
        r = subprocess.run([VM, "--debug", program], input="q\n", capture_output=True,
                           text=True, timeout=5)
        self.assertIn("> 0000: LDB  AX, [BX + 65535]", r.stdout)
        self.assertIn("  0003: STB  [BX + 64], AL", r.stdout)

    # One source line per instruction form, written exactly as the debugger
    # disassembles it.
    ROUND_TRIP = [
        "NOP", "HLT", "ADD  0x0001", "SUB  0x0002", "MUL  0x0003", "DIV  0x0004",
        "AND  0x0005", "OR   0x0006", "XOR  0x0007", "NOT",
        "MOV  AX, 0x1234", "MOV  BX, 0x0001", "MOV  CX, 0xFFFF", "MOV  DX, 0x00A0",
        "MOV  SP, 0xFFFE", "MOV  [0x2000], AX", "MOV  [0x2002], BX", "MOV  [0x2004], DX",
        "MOV_BA", "STBA", "LDBA", "MOV  AX, [0x2000]", "MOV  AL, [0x2001]",
        "STE", "STG", "STL", "STH", "CLE", "CLG", "CLL", "CLH",
        "PUSH AX", "PUSH BX", "PUSH CX", "PUSH DX", "PUSH 0x1234",
        "POP  AX", "POP  BX", "POP  CX", "POP  DX",
        "CMP  0x0009", "JMP  0x0010", "JE   0x0011", "JNE  0x0012", "JG   0x0013",
        "JL   0x0014", "CALL 0x0015", "RET", "INT  0x0021", "SHL  AX, 3", "SHR  AX, 15",
        "MOV  AX, [BX + 2]", "MOV  AX, [SP + 4]", "MOV  [BX + 6], AX",
        "MOV  [SP + 65535], AX", "LDB  AX, [BX + 0]", "STB  [BX + 64], AL",
    ]

    def disassemble(self, lines):
        """Assembles up to four lines and returns the debugger's listing and bytes."""
        program = self.work / "listing.asm"
        program.write_text("\n".join(lines) + "\n", encoding="ascii")
        r = subprocess.run([VM, "--debug", program], input="m 0\nq\n", capture_output=True,
                           text=True, timeout=5)
        self.assertEqual(r.stderr, "")
        listing, dump = r.stdout.split("Dump 0000:")
        text = re.findall(r"^ [> ] ([0-9A-F]{4}): (.*)$", listing, re.M)
        memory = bytes.fromhex("".join(re.findall(r"^  [0-9A-F]{4}: ((?:[0-9A-F]{2} ){16})",
                                                  dump, re.M)))
        return [(int(address, 16), line) for address, line in text][:len(lines)], memory

    def test_disassembly_round_trip(self):
        header = (ROOT / "include/inventix.h").read_text()
        enum = re.search(r"enum e_opcode \{(.*?)\};", header, re.S).group(1)
        opcodes = {int(v, 16) for v in re.findall(r"=\s*(0x[0-9A-Fa-f]+)", enum)}
        covered = set()
        for i in range(0, len(self.ROUND_TRIP), 4):
            source = self.ROUND_TRIP[i:i + 4]
            listing, memory = self.disassemble(source)
            with self.subTest(source=source):
                self.assertEqual([line for _, line in listing], source)
                covered.update(memory[address] for address, _ in listing)
                # The listing reassembles to the same bytes.
                again = self.disassemble([line for _, line in listing])[1]
                self.assertEqual(again, memory)
        self.assertEqual(covered, opcodes)
        # Bytes that are not opcodes list as data the assembler accepts back.
        listing, memory = self.disassemble(["DB 0x00", "DB 0xFF", "DB 0x22", "HLT"])
        self.assertEqual([line for _, line in listing], ["DB 0x00", "DB 0xFF", "DB 0x22", "HLT"])
        self.assertEqual(memory[:4], bytes([0x00, 0xff, 0x22, 0x02]))

    def test_character_literal_operands(self):
        # ',' and '+' inside a character literal are operands, not the
        # separators between them (found by fuzz/vm.c).
        cases = [("MOV [','], DX", "MOV  [0x002C], DX"), ("MOV AX, ['+']", "MOV  AX, [0x002B]"),
                 ("MOV [BX+'+'], AX", "MOV  [BX + 43], AX"), ("STB [BX + ','], AL", "STB  [BX + 44], AL"),
                 ("LDB AX, [BX+',']", "LDB  AX, [BX + 44]"), ("MOV AX, [SP+'+']", "MOV  AX, [SP + 43]"),
                 ("CMP AX, ','", "CMP  0x002C"), ("PUSH ','", "PUSH 0x002C")]
        for i in range(0, len(cases), 4):
            source = [line for line, _ in cases[i:i + 4]]
            with self.subTest(source=source):
                listing, _ = self.disassemble(source)
                self.assertEqual([line for _, line in listing], [want for _, want in cases[i:i + 4]])

    def test_arithmetic_and_flags(self):
        for expression, value in [("ADD AX, 1", 0), ("SUB AX, 2", 65533),
                                  ("MUL AX, 65535", 1), ("DIV AX, 255", 257),
                                  ("AND AX, 3", 3), ("XOR AX, 65535", 0),
                                  ("SHL AX, 16", 0), ("SHR AX, 15", 1), ("NOT", 0)]:
            with self.subTest(expression=expression):
                branch = "JNE" if value == 0 else "JE"
                source = f"""MOV AX, 65535
CMP AX, 65535
{expression}
{branch} fail
CMP AX, {value}
JNE fail
HLT
fail: MOV AX, 0x4c01
INT 0x21"""
                for options in [[], ["--jit"]]:
                    self.run_vm(source, *options)

    def test_stack_and_branches(self):
        # A CALL at zero pushes return address 3, also the encoded DX selector.
        self.run_vm("""CALL outer
HLT
outer: MOV AX, 0xfffe
PUSH AX
CALL inner
POP BX
PUSH BX
POP AX
CMP AX, -1
JL ok
fail: MOV AX, 0x4c01
INT 0x21
ok: RET
inner: MOV AX, 9
CMP AX, 2
JG ok
JMP fail""", "--max-instr", "50", "--stats", "stack.json")
        self.assertEqual(json.loads((self.work / "stack.json").read_text())["exit_reason"], "hlt")
        for source in ["POP BX", "RET", "MOV SP, 1\nPUSH DX", "MOV SP, 1\nCALL 0"]:
            self.run_vm(source, expected=1)
        self.run_vm("JMP 0xffff", "--jit", expected=1)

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

    def test_profile(self):
        profile, stats = self.work / "profile.json", self.work / "stats.json"
        loop = """MOV AX, 3
again: SUB AX, 1
CALL check
JNE again
MOV AX, 0x4c00
INT 0x21
check: CMP AX, 0
RET"""
        # A budget of 7 stops the second pass after its SUB.
        for args, expected in [
            ([], {"MOV": 2, "SUB": 3, "CALL": 3, "CMP": 3, "RET": 3, "JNE": 3, "INT": 1}),
            (["--max-instr", "7"], {"MOV": 1, "SUB": 2, "CALL": 1, "CMP": 1, "RET": 1, "JNE": 1}),
            (["--jit"], {"MOV": 2, "SUB": 3, "CALL": 3, "CMP": 3, "RET": 3, "JNE": 3, "INT": 1}),
        ]:
            with self.subTest(args=args):
                self.run_vm(loop, *args, "--profile", profile, "--stats", stats)
                counts = json.loads(profile.read_text())
                self.assertEqual({k: v for k, v in counts.items() if v}, expected)
                self.assertEqual(sum(counts.values()),
                                 json.loads(stats.read_text())["retired_instructions"])
        # Every mnemonic is reported, and a faulting instruction does not retire.
        self.run_vm("NOP\nPOP BX", "--profile", profile, expected=1)
        counts = json.loads(profile.read_text())
        self.assertEqual((counts["NOP"], counts["POP"], counts["HLT"]), (1, 0, 0))
        self.assertEqual(sum(counts.values()), 1)
        self.assertLessEqual({"LDB", "STB", "SHL", "STE", "CLL"}, counts.keys())
        self.assertEqual(list(counts), sorted(counts))
        self.run_vm("HLT", "--profile", self.work / "missing" / "profile.json", expected=1)
        result = subprocess.run([VM, "--profile", profile], cwd=self.work, stdin=subprocess.DEVNULL,
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 1)

    def test_no_host_fs(self):
        target = self.work / "guest.dat"
        target.write_bytes(b"original")
        for function in [0x3d01, 0x3e00, 0x3f00, 0x4000]:
            source = f"""MOV DX, path
MOV AX, {function}
INT 0x21
JNE fail
CMP AX, 5
JNE fail
HLT
fail: MOV AX, 0x4c01
INT 0x21
path: DB "guest.dat", 0"""
            self.run_vm(source, "--no-host-fs")
        self.assertEqual(target.read_bytes(), b"original")
        self.run_vm('MOV DX, path\nMOV AX, 0x3d01\nINT 0x21\nHLT\npath: DB "guest.dat", 0')
        self.assertEqual(target.read_bytes(), b"")

    def test_preload(self):
        payload = self.work / "payload"
        payload.write_bytes(b"\x05\x4c")
        self.run_vm("MOV AX, [0xfffe]\nINT 0x21", "--load", "0xfffe", payload, expected=5)
        for address in ["0xffff", "0x10000", "-1", "4x"]:
            self.run_vm("HLT", "--load", address, payload, expected=1)
        for budget in ["", "-1", "1x", str(2**64)]:
            self.run_vm("HLT", "--max-instr", budget, expected=1)

    def render(self, payload):
        stats = self.work / "field.json"
        profile = self.work / "profile.json"
        frames = self.work / "field.rgb"
        frames.unlink(missing_ok=True)  # --frames appends
        self.run_vm((ROOT / "examples/field.asm").read_text(), "--headless", "--no-host-fs",
                    "--load", "0x6000", payload, "--frames", frames,
                    "--max-instr", "50000000", "--stats", stats, "--profile", profile)
        counts = json.loads(stats.read_text())
        self.assertEqual(sum(json.loads(profile.read_text()).values()), counts["retired_instructions"])
        self.assertEqual((counts["exit_reason"], counts["presents"]), ("hlt", 1))
        self.assertTrue(0 < counts["retired_instructions"] < 50000000)
        raw = frames.read_bytes()
        self.assertEqual(len(raw), 4096)
        return raw

    def test_golden_field(self):
        fixture = ROOT / "tests/fixtures/field.bin"
        self.assertEqual(fixture.stat().st_size, 4352)
        raw = self.render(fixture)
        self.assertEqual(hashlib.sha256(raw).hexdigest(), fixture.with_suffix(".sha256").read_text().strip())

    def test_contour_and_clipped_markers(self):
        grid = bytes([127] * 32 + [128] * 32) * 64
        points = bytes([0, 0, 0, 1, 63, 63, 1, 7, 5, 5, 1, 0])
        fixture = self.work / "edges.bin"
        fixture.write_bytes(grid + points + bytes(256 - len(points)))
        raw = self.render(fixture)
        expected = bytearray((bytes([0x05] * 32 + [0xb6] + [0x25] * 31)) * 64)
        for i in [0, 1, 64]:
            expected[i] = 0x77
        expected[65] = 0
        expected[-1] = expected[-66] = 0xf4
        expected[-2] = expected[-65] = 0
        self.assertEqual(raw, expected)

    def test_flip_mask(self):
        grid = bytes(4096)
        points = bytes([10, 10, 0, 1]) + bytes(252)
        plain = self.work / "plain.bin"
        plain.write_bytes(grid + points)
        mask = bytearray(4096)
        for i in [0, 10 * 64 + 10, 4095]:
            mask[i] = 1
        masked = self.work / "masked.bin"
        masked.write_bytes(grid + points + mask)
        before, after = self.render(plain), self.render(masked)
        # Point markers are drawn after the field, so the masked cell under one keeps its marker.
        self.assertEqual([i for i in range(4096) if before[i] != after[i]], [0, 4095])
        self.assertEqual((after[0], after[4095]), (0xf4, 0xf4))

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
