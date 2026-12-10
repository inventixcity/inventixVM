"""Writes a binary file as a C array: bin2c.py INPUT NAME OUTPUT."""
import sys
from pathlib import Path

data = Path(sys.argv[1]).read_bytes()
name = sys.argv[2]
rows = [", ".join(f"0x{b:02x}" for b in data[i:i + 16]) for i in range(0, len(data), 16)]
Path(sys.argv[3]).write_text(
    f"/* Generated from {Path(sys.argv[1]).as_posix()}. */\n"
    f"static const unsigned char {name}[{len(data)}] = {{\n    " + ",\n    ".join(rows) + "\n};\n",
    encoding="ascii", newline="\n")
