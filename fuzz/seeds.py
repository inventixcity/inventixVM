"""Writes the fuzzing seed corpus: example programs and the programs
embedded in the integration tests, one file each."""
import hashlib
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]


def programs():
    for path in sorted(ROOT.glob("examples/*.asm")) + sorted(ROOT.glob("*.asm")):
        yield path.read_bytes()
    for path in sorted(ROOT.glob("tests/*.py")):
        for match in re.finditer(r'"""(.*?)"""', path.read_text(encoding="utf-8"), re.S):
            text = match.group(1)
            # Docstrings are prose; programs have at least one instruction line.
            if re.search(r"^\s*(\w+:\s*)?(MOV|HLT|JMP|DB|INT|NOP)\b", text, re.M | re.I):
                yield text.encode("utf-8")


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    count = 0
    for data in programs():
        (out / hashlib.sha1(data).hexdigest()).write_bytes(data)
        count += 1
    print(f"{count} seeds in {out}")


if __name__ == "__main__":
    main()
