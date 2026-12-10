#!/usr/bin/env python3
import re
from pathlib import Path

path = Path(__file__).resolve().parents[1] / "src" / "types.cpp"
text = path.read_text(encoding="utf-8")

pat = re.compile(
    r'type_error\(0, "([^"]*?) at line " \+\s*std::to_string\(([^)]+)\)\)'
)

def repl(m: re.Match) -> str:
    return f'type_error({m.group(2)}, "{m.group(1)}")'

text, n = pat.subn(repl, text)
path.write_text(text, encoding="utf-8")
print(f"fixed {n} line numbers")