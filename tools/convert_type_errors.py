#!/usr/bin/env python3
import re
import sys
from pathlib import Path

path = Path(__file__).resolve().parents[1] / "src" / "types.cpp"
text = path.read_text(encoding="utf-8")
if '#include "diag.hpp"' not in text:
    text = text.replace('#include "types.hpp"\n', '#include "types.hpp"\n#include "diag.hpp"\n')

if "[[noreturn]] void type_error" not in text:
    needle = "namespace {\n\nbool ffi_scalar_type"
    insert = """namespace {

[[noreturn]] void type_error(int line, const std::string& msg) {
  diag::fail(line > 0 ? line : 0, 0, msg);
}

bool ffi_scalar_type"""
    text = text.replace(needle, insert)

pat = re.compile(
    r'throw std::runtime_error\("(.+?) at line " \+ std::to_string\(([^)]+)\)\);'
)

def at_line_repl(m: re.Match) -> str:
    msg = m.group(1).replace("\\", "\\\\").replace('"', '\\"')
    var = m.group(2)
    return f'type_error({var}, "{msg}");'

text, n1 = pat.subn(at_line_repl, text)

pat2 = re.compile(r"throw std::runtime_error\((.+?)\);", re.DOTALL)

def plain_repl(m: re.Match) -> str:
    inner = m.group(1).strip()
    if inner.startswith("type_error("):
        return m.group(0)
    return f"type_error(0, {inner});"

text, n2 = pat2.subn(plain_repl, text)
path.write_text(text, encoding="utf-8")
print(f"converted at_line={n1} plain={n2}")