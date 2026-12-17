# mylang language reference

**Status:** living document. Any change to syntax, semantics, builtins, types, or the compiler pipeline **must** update this file in the same change. See `.cursor/rules/language-docs.mdc`.

**Compiler:** `mylangc` (C++20) → LLVM IR → native executable via `clang`.

---

## 1. Design goals

- Python-like expression and statement vocabulary
- Blocks closed with `end` — **not** indentation-sensitive
- **No colons** after `def` / `if` / `elif` / `else` / `while` / `for`
- Local type inference with optional type annotations (`let x: T`, `def f(a: T) -> R`, struct fields, `const`)
- Ahead-of-time compilation to LLVM IR and linking to an executable

---

## 2. Lexical structure

### 2.1 Source encoding

UTF-8 source files. Identifiers are ASCII letters, digits, and `_` (must not start with a digit).

### 2.2 Comments

`#` starts a comment to end of line.

```text
# this is a comment
let x = 1  # trailing comment
```

### 2.3 Whitespace and newlines

Spaces and tabs separate tokens. Newlines are significant as statement separators (Python-like), but indentation width is ignored for structure.

### 2.4 Keywords

| Keyword | Role |
|---------|------|
| `def` | function definition |
| `end` | close a block |
| `if` / `elif` / `else` | conditional |
| `while` | loop |
| `for` / `in` | range loop |
| `return` | return from function |
| `let` | introduce a local binding |
| `true` / `false` | boolean literals |
| `and` / `or` / `not` | boolean operators |
| `break` / `continue` | loop control |
| `pass` | no-op statement |

### 2.5 Literals

| Form | Type | Notes |
|------|------|-------|
| `42`, `0`, `1_000_000`, `0xFF`, `0b1010` | `int` | decimal, hex (`0x`/`0X`), binary (`0b`/`0B`), optional `_` digit separators |
| `3.14`, `0.5`, `1_000.5` | `float` | requires digits on both sides of `.` today (`1.` / `.5` are **not** accepted) |
| `"hello"`, `'x'` | `str` | single-line; escapes: `\n` `\r` `\t` `\0` `\a` `\b` `\f` `\v` `\\` `\'` `\"` `\xNN` `\uNNNN` `\u{H...}`; unknown escapes are lex errors |
| `r"C:\dir"`, `r'\d+'` | `str` | raw string (no backslash escape processing) |
| `"""..."""`, `'''...'''`, `r"""..."""` | `str` | multiline string (normalizes `\r\n` to `\n`; allows unescaped inner quotes) |
| `f"x={x + 1}"`, `rf"..."`, `f"""..."""` | `str` | interpolated f-string (`{{` / `}}` for literal braces; expressions converted via `str(...)`; nested quotes inside `{...}` supported) |
| `true` / `false` | `bool` | |

### 2.6 Operators and punctuators

```text
( ) [ ] { } , . .. ... -> :
=  +=  -=  *=  /=  &=  |=  ^=  <<=  >>=
+  -  *  /  %  &  |  ^  ~  <<  >>
==  !=  <  >  <=  >=
```

`..` is used in `for` ranges (`lo..hi`) and array/string slices (`xs[lo..hi]`).

---

## 3. Program structure

A program is a sequence of **top-level** `import`, `from ... import`, `link`, `const`, `extern`, `struct`, `enum`, `interface`, `impl`, and `def` declarations (any order). There is no top-level executable code outside functions.

Top-level `const` declares an immutable compile-time constant (`int`, `u8`, `usize`, `float`, `bool`, or `str`) from a constant expression (literals, unary/binary ops, and earlier constants, including qualified `mod.CONST`):

```text
const WM_DESTROY = 0x0002
const MASK: u8 = 0x0F
const ALL = FLAG_A | FLAG_B
```

### 3.1 Imports

```text
import math
import "lib/helpers.myl"
import lib.math
import lib.str as s
from lib.path import join, dirname as dir_of
```

- `import math` loads `math.myl` from the **same directory** as the file being compiled (flat merge)
- `import "path"` loads a path relative to that directory (`.myl` appended if missing); paths are **not** dotted-to-slash rewritten
- `import lib.math` loads `lib/math.myl` and exposes that file’s `def` / `struct` / `enum` / `interface` / `const` names under the **last** path segment as a qualifier (`math.square`, `math.Point`, …)
- **Aliased imports**: `import lib.str as s` (or `import "path.myl" as p`) binds a file-scoped alias for the module qualifier without reloading or duplicating the module
- **Selective imports**: `from lib.path import join, basename as base_name` (optional parenthesized multiline list `( ... )`) imports only the named symbols into the importing file's scope while keeping the module's internal helpers qualified; missing symbols are rejected at compile time
- Flat imports merge symbols into the global program scope
- Imported files are processed first (depth-first)
- Duplicate `struct` / `enum` / `interface` / `def` names across files are an error
- Import cycles are rejected

### 3.2 Native libraries (FFI)

Declare C ABI symbols from shared libraries / import libraries and pass extra inputs to the linker:

```text
link "-luser32"
link "-lm"

extern def puts(s: str) -> int
extern def mem_alloc as "malloc"(n: usize) -> ptr
extern def MessageBoxA(hwnd: int, text: str, caption: str, flags: int) -> int
```

- `link "…"` adds a string argument to the `clang` link line (for example `-luser32` / `-lkernel32` with LLVM `clang` on Windows, `-lm` on Linux). Optional platform guard: `link "…" if windows` / `linux` / `macos` / `unix`. `link` lines from imported `.myl` files are merged.
- `extern def` has **no body** and no `end` — it is a single-line signature declaration.
- **`extern def name as "symbol"`** binds a mylang name to a different **linker symbol** (for example `mem_alloc` → `malloc`). The quoted name is the LLVM/C symbol; reserved-name checks apply to that symbol, not the mylang name.
- Every `extern def` parameter and the return type **must** be annotated. Trailing `...` is allowed after at least one fixed parameter for C variadic functions (e.g. `extern def c_sprintf as "sprintf"(buf: ptr, fmt: str, ...) -> int`).
- Allowed FFI types: `int`, `i64`, `u8`, **`usize`** (C `size_t`, lowered as `i64`), `float`, `bool`, `str`, `ptr`, and `void` (return only).
- `int` arguments unify with `usize` parameters; the compiler zero-extends to `i64` at the call.
- Calls use the host **C calling convention** (same as LLVM’s default C ABI). At the native boundary, `extern` **`bool` parameters and returns use `i32`** (Win32 `BOOL`-friendly); mylang `bool` results are converted via `r != 0`.
- **`extern dyn def name(params...) -> ret`** declares a **typed dynamic function-pointer signature** (no linker symbol). Call it by passing the `ptr` from `dlsym` or `fn_ptr` as the first argument (`name(fp, args...)`); it performs the same null-pointer abort check and C ABI coercions (`bool`, `usize`, `...`) as `extern def`, replacing ad-hoc `raw_call*` variants.
- **`defer <stmt>`** registers a function-scoped cleanup statement (such as `defer c_rt.free(buf)` or `defer dlclose(lib)`) that runs in LIFO order on function exit (including early `return`, after evaluating any return expression) if reached at runtime.
- `extern` symbols cannot reuse compiler/runtime names (`printf`, `atoi`, `dlopen`, `main`, …).
- On **qualified import**, the mylang name is prefixed (`c_rt.puts`) but the C symbol stays the short name unless `as "…"` is used.

### 3.3 Dynamic libraries

Every linked executable includes a tiny C runtime (`mylang_rt.c`). Builtins:

| Builtin | Signature | Behavior |
|---------|-----------|----------|
| `dlopen(path)` | `(str) -> ptr` | `LoadLibrary` / `dlopen`; `dlopen("")` loads the host C library (`ucrtbase.dll` / `libc.so.6`) |
| `dlsym(lib, name)` | `(ptr, str) -> ptr` | `GetProcAddress` / `dlsym` on that handle (no fallback if the handle is non-null) |
| `is_null(p)` | `(ptr) -> bool` | whether `p` is null |
| `null()` | `() -> ptr` | null native pointer |
| `dlclose(lib)` | `(ptr) -> int` | `FreeLibrary` / `dlclose` (0 = success) |
| `dlerror()` | `() -> str` | thread-local diagnostic message for the last failed `dlopen` / `dlsym` / `dlclose` |
| `raw_call0(f)` | `(ptr) -> int` | C cdecl call `int f()` |
| `raw_call1(f, a)` | `(ptr, int) -> int` | C cdecl `int f(int)` |
| `raw_call1s(f, s)` | `(ptr, str) -> int` | C cdecl `int f(char*)` |
| `raw_call1f(f, x)` | `(ptr, float) -> float` | C cdecl `double f(double)` |
| `raw_call2(f, a, b)` | `(ptr, int, int) -> int` | C cdecl `int f(int, int)` |
| `raw_call3` / `raw_call4` | `(ptr, int, …) -> int` | C cdecl `int f(int, …)` (3 or 4 int args) |
| `raw_call4isss` | `(ptr, int, str, str, int) -> int` | e.g. `MessageBoxA` via `dlsym` |
| `raw_call0v(f)` | `(ptr) -> void` | C cdecl `void f()` |
| `raw_call0p(f)` | `(ptr) -> ptr` | C cdecl `void* f()` |
| `raw_call1p(f, n)` | `(ptr, usize) -> ptr` | C cdecl `void* f(size_t)` (`int` args zero-extend to `i64`) |
| `raw_call1pp(f, p)` | `(ptr, ptr) -> ptr` | C cdecl `void* f(void*)` |
| `raw_call1v(f, p)` | `(ptr, ptr) -> void` | C cdecl `void f(void*)` (e.g. `free`) |
| `raw_call2pp(f, a, b)` | `(ptr, ptr, ptr) -> int` | C cdecl `int f(void*, void*)` |
| `raw_call2pi` / `raw_call2ip` | `(ptr, ptr, int)` / `(ptr, int, ptr)` | mixed `ptr` / `int` → `int` |
| `raw_call2ss` / `raw_call2sp` | `(ptr, str, str)` / `(ptr, str, ptr)` | e.g. `strcmp`, `fputs`-style calls |
| `raw_call2ff` | `(ptr, float, float) -> float` | two `double` args |
| `raw_call3ppi` | `(ptr, ptr, ptr, usize) -> ptr` | e.g. `memcpy` via `dlsym` |
| `raw_call3ipi` | `(ptr, int, ptr, int) -> int` | C cdecl `int f(int, void*, int)` |
| `ptr_to_int(p)` | `(ptr) -> int` | `ptrtoint` (truncates to 32 bits — fine for null/small handles) |
| `int_to_ptr(n)` | `(int) -> ptr` | `inttoptr` via `i64` (Win32-style null/small handles) |
| `ptr_to_usize(p)` | `(ptr) -> usize` | full pointer width as `usize` |
| `usize_to_ptr(n)` | `(usize) -> ptr` | `inttoptr` from `i64` (`int` args zero-extend) |
| `ptr_to_str(p)` / `str_to_ptr(s)` | `(ptr) -> str` / `(str) -> ptr` | zero-cost pointer/C-string cast |
| `ptr_add(p, off)` | `(ptr, int\|usize) -> ptr` | byte-offset pointer arithmetic (`getelementptr i8`) |
| `ptr_diff(a, b)` | `(ptr, ptr) -> i64` | signed byte difference `a - b` between two pointers |
| `load_u8(p)` / `store_u8(p, v)` | `(ptr) -> int` / `(ptr, int) -> void` | read/write unsigned byte (`0..255`) at `p` |
| `load_u16(p)` / `store_u16(p, v)` | `(ptr) -> int` / `(ptr, int) -> void` | read/write unsigned 16-bit integer (`0..65535`, e.g. Win32 `wchar_t`) |
| `load_i16(p)` / `store_i16(p, v)` | `(ptr) -> int` / `(ptr, int) -> void` | read/write signed 16-bit integer (`-32768..32767`) |
| `load_i32(p)` / `store_i32(p, v)` | `(ptr) -> int` / `(ptr, int) -> void` | read/write 32-bit `int` at `p` |
| `load_i64(p)` / `store_i64(p, v)` | `(ptr) -> i64` / `(ptr, int\|i64\|usize) -> void` | read/write signed 64-bit integer at `p` |
| `load_f32(p)` / `store_f32(p, v)` | `(ptr) -> float` / `(ptr, float) -> void` | read/write 32-bit IEEE 754 `float` (widened to/from `double`) |
| `load_f64(p)` / `store_f64(p, v)` | `(ptr) -> float` / `(ptr, float) -> void` | read/write 64-bit `float` at `p` |
| `load_usize(p)` / `store_usize(p, v)` | `(ptr) -> usize` / `(ptr, int\|usize) -> void` | read/write 64-bit `usize` at `p` |
| `load_ptr(p)` / `store_ptr(p, v)` | `(ptr) -> ptr` / `(ptr, ptr) -> void` | read/write pointer at `p` |
| `array_ptr(a)` | `([T]) -> ptr` | raw backing buffer pointer of array `a` |
| `bytes_from_ptr(p, n)` | `(ptr, int\|usize) -> [u8]` | wrap a raw byte buffer pointer + length as a packed `[u8]` array |
| `u8(x)` | `(int\|u8\|usize) -> u8` | truncate integer to unsigned 8-bit byte |
| `sizeof(T)` | `(Type) -> usize` | C-ABI byte size of scalar or struct type `T` |
| `alignof(T)` | `(Type) -> usize` | C-ABI alignment in bytes of scalar, struct, or enum type `T` |
| `offsetof(S, field)` | `(Struct, field) -> usize` | exact C-ABI byte offset of `field` within struct `S` |
| `addr_of(x)` | `(lvalue) -> ptr` | address of a local variable, struct field, or array element (for C out-params / structs) |
| `fn_ptr(f)` | `(func) -> ptr` | C-ABI function pointer to a top-level `def` or `extern def` (for callbacks such as `qsort` or `WNDPROC`) |

`raw_call*` are low-level: the signature must match the real function or behavior is undefined. A **null** function pointer aborts with an FFI error message. Prefer `extern def` when the symbol is available at link time.

On Unix, the driver passes `-ldl` and `-lm` when linking. On Windows, `kernel32` is used via the system linker.

Group FFI stubs in a `.myl` file and import them qualified (`import lib.c_rt` → `c_rt.puts(…)`, `import lib.fs` → `fs.try_read_text(…)` / `fs.try_read_u8(…)` / `fs.try_open(…)`, `import lib.json` → `json.parse(…)` / `json.stringify_pretty(…)`, `import lib.os` → `os.args()` / `os.env(…)` / `os.cwd()` / `os.clock_ms()`, `import lib.str` → `str.trim(…)` / `str.split(…)` / `str.join(…)` / `str.replace(…)` / `str.parse_i64(…)` / `str.parse_float(…)`); see `examples/lib/` and `examples/scripting_demo.myl`. Link-time Win32 imports: `examples/ffi_kernel32.myl`, `examples/win32_messagebox.myl`, `examples/win32_hello_window.myl` (interactive GUI).

Every program must define:

```text
def main()
  ...
  return 0
end
```

- `main` takes **no parameters**
- `main` must return `int` (used as the process exit code)

---

## 4. Types

Types are **mostly inferred**. Optional annotations constrain types at `let`, on `def` parameters, and on `def` return types.

| Type | Description | LLVM lowering (current) |
|------|-------------|-------------------------|
| `int` | 32-bit signed integer | `i32` |
| `i64` | 64-bit signed integer (`i64(x)` conversion, signed arithmetic/shifts/comparisons) | `i64` |
| `u8` | 8-bit unsigned byte (`[u8]` stores 1 byte/element; `u8(x)` / `int(b)` conversions) | `i8` |
| `usize` | unsigned size (`size_t`) / pointer width (`extern` params/returns, `ptr_to_usize`/`usize_to_ptr`, `sizeof`) | `i64` |
| `float` | IEEE-754 double | `double` |
| `bool` | boolean | `i1` |
| `str` | null-terminated UTF-8 C string | `ptr` |
| `ptr` | opaque native pointer (FFI handles, `dlsym` results) | `ptr` |
| `[T]` | homogeneous dynamic array (golden-ratio growth) | `%Array = { i32 len, i32 cap, ptr data }` |
| `{K: V}` | hash map / dictionary (reference semantics, golden-ratio rehash) | `ptr` (`MylangMap*`) |
| `StructName` | user-defined record | `%StructName = { …fields… }` |
| `EnumName` | user-defined enum / tagged union | `i32` (unit-only) or `%EnumName = { i32, [N x i64] }` |
| `(T1, …) -> R` | function | LLVM function |
| `void` | only as the result of some builtins / empty `return` | `void` |

### 4.1 Inference rules (summary)

- Literals fix a concrete type
- `let x = e` binds `x` to the type of `e`
- Assignment and compound assignment require an existing binding and unify types
- Binary arithmetic requires numeric operands; `int` and `float` may mix (promoted to `float`)
- `%` requires `int`
- Comparisons on numbers yield `bool`
- `==` / `!=` on `str` compare contents
- `and` / `or` / `not` require `bool` and short-circuit
- Array literals unify element types; empty `[]` defaults element type to `int`
- Array storage sizes use host pointer width (`ptr` / `str` → 8 bytes on 64-bit) and C-like struct layout for struct elements
- Function parameter and return types are inferred from use (monomorphic)
- Optional annotations override or constrain inference (must unify)

### 4.2 Type annotation syntax

```text
let x: int = 1
let xs: [int] = [1, 2]
let p: Point = Point(1, 2)

def f(a: int, b: float) -> int
  ...
end
```

Annotation forms:

| Syntax | Meaning |
|--------|---------|
| `int` `float` `bool` `str` | primitives |
| `StructName` | user struct |
| `[T]` | array of `T` |

Struct fields may optionally be annotated (`x: int`). Colons here are **only** for types, not for control-flow headers.

---

## 5. Expressions

Precedence (high → low):

1. Primary: literals, names, `(…)`, `[…]`, `{…}`
2. Postfix: call `f(…)`, index/slice `a[i]` / `a[lo..hi]`, field `a.x`
3. Unary: `-x`, `~x`, `not x`
4. `* / %`
5. `+ -` (also string and array concatenation)
6. Shifts: `<< >>` (arithmetic right shift on `int`; logical on `u8` / `usize`)
7. Bitwise AND: `&`
8. Bitwise XOR: `^`
9. Bitwise OR: `|`
10. Comparisons: `== != < > <= >=`
11. `and`
12. `or`

### 5.1 Calls

```text
f(a, b)
print(x)
len(xs)
assert(cond)
```

Trailing commas are allowed in argument lists.

### 5.2 Arrays, slicing, and splicing

```text
let xs = [1, 2, 3,]
xs[0]
xs[-1]                  # negative indexing (from end)
xs[i] = 9
xs[1..3]                # slice (also xs[..hi], xs[lo..], xs[..], negative bounds)
xs + ys                 # array concatenation
len(xs)
cap(xs)
push(xs, 4)             # in-place append (golden-ratio ~1.618x capacity growth)
pop(xs)                 # in-place pop
splice(xs, lo, hi, repl)      # functional splice -> new [T]
splice_mut(xs, lo, hi, repl)  # in-place splice on mutable list
```

- Indexing is 0-based; negative indices normalize as `len + idx`
- Out-of-range indices and slice bounds abort the program at runtime
- Arrays are heap-allocated; element type is homogeneous (see `examples/slice_splice.myl`)

### 5.3 Strings

```text
"hello " + "world"
"a" == "a"
"a" != "b"
len(s)                  # byte length
s[0]                    # byte at index as u8 (supports negative indices)
s[lo..hi]               # byte-indexed substring slice (supports negative bounds)
splice(s, lo, hi, repl) # replace/insert/delete substring
str_bytes(s)            # str -> [u8]
bytes_to_str(bs)        # [u8] -> str
```

### 5.4 Dictionaries (`{K: V}`)

```text
let ages: {str: int} = {"alice": 30, "bob": 25}
let empty: {int: str} = {}
ages["carol"] = 28
ages["alice"]               # lookup (aborts if key missing)
get(ages, "dan", 0)         # safe lookup with default value
has(ages, "bob")            # membership check -> bool
del(ages, "bob")            # remove key -> bool
len(ages)                   # entry count -> int
keys(ages)                  # -> [K]
values(ages)                # -> [V]
for k in ages               # iterate keys
  print(k)
end
```

- Hashable key types: `str`, `int`, `u8`, `usize`, `bool`, `ptr`, and unit `enum`s
- Value types: any `mylang` type (including `[T]`, `struct`, `enum`, and nested `{K2: V2}`)
- Backed by an open-addressing hash table with golden-ratio (~1.618×) bucket growth and reference semantics across function calls (see `examples/dict_demo.myl`)

---

## 6. Statements

### 6.1 `let` and assignment

```text
let x = 1
x = x + 1
x += 2
x -= 1
x *= 3
x /= 2
```

`let` introduces a new local. Plain / compound assignment updates an existing local.

Index assignment:

```text
xs[i] = value
```

### 6.2 `return`

```text
return
return expr
```

### 6.3 `pass`

Does nothing.

### 6.4 `if`

```text
if cond
  ...
elif other
  ...
else
  ...
end
```

No colon after the condition. `elif` / `else` are optional. The block ends with `end`.

### 6.5 `while`

```text
while cond
  ...
  break
  continue
end
```

### 6.6 `for`

Integer range (exclusive end, Python `range`-like):

```text
for i in lo..hi
  ...
end
```

Iterate array elements (binds each element; does not yield indices):

```text
for x in xs
  ...
end
```

`break` / `continue` are allowed in both forms.

### 6.7 Expression statements

Any expression may stand alone as a statement (typically a call).

---

## 7. Structs

```text
struct Point
  x
  y
end
```

- Fields are named; types are inferred from construction and use
- Construct with `Point(args…)` — one argument per field, in declaration order
- Read with `p.x`; assign with `p.x = value`, nested `p.inner.x = value`, or indexed `ps[i].x = value` (see `examples/struct_lvalue.myl`)
- Arrays of struct values work: `[Point(1, 2), Point(3, 4)]`, indexed reads `ps[0].x`, and indexed writes `ps[0].x = …` (see `examples/struct_array.myl`, `examples/struct_lvalue.myl`)
- If a parameter’s type is still unknown, a field access may pin it to the unique struct that declares that field (error if ambiguous)
- Struct names must not collide with function names

---

## 7.1 Enums and `match`

Enums support both unit variants and tagged-union payload variants:

```text
enum Color
  Red
  Green
  Blue
end

enum TextResult
  Ok(str)
  Err(str)
end
```

- Construct variants with `Color.Red` or `TextResult.Ok("hello")` (or `mod.Enum.Variant` for qualified imports)
- Unit-only enums lower to `i32` (`sizeof(Color) == 4`) and support `==` / `!=`
- Enums with payload variants lower to `{ i32, [N x i64] }` tagged unions
- Destructure and branch with `match` (also works on `int`, `u8`, `bool`, and `str`):

```text
match res
  case TextResult.Ok(text):
    print(text)
  case TextResult.Err(_):
    print("failed")
end
```

- `match` on an enum is checked for exhaustiveness (every variant must be covered unless a `case _:` wildcard arm is present)
- Use `_` inside a variant pattern (e.g. `case Shape.Rect(w, _):`) to ignore a payload field (see `examples/enum_match.myl`)

---

## 8. Functions

```text
def add(a, b)
  return a + b
end
```

- Positional and named arguments, plus optional trailing default values (`def f(a: int, b: int = 1)`)
- **`mut` reference parameters & `mut self` methods**: Prefix any parameter with contextual `mut` (`def bump(mut x: int)`, `def Counter.inc(mut self, n: int)`) to pass a caller variable, field, or array element by mutable reference (`ptr`) and mutate it in place (including `self.val += n` and `xs.push(...)`). Passing a non-lvalue or `const` to a `mut` parameter is a compile-time error.
- Trailing commas allowed in parameter lists
- Recursion is allowed
- First-class lambdas and closures (`fn(x: int) => x + 1` or multiline `fn(...) -> R ... end`). Local variables captured by a closure and mutated (inside any closure or in the enclosing scope) are automatically heap-boxed so closures and the enclosing scope share mutable state transparently.
- **Compile-time `interface` constraints**: Declare lightweight interfaces (`interface Printable ... end`) with method signatures (supporting `self`, `mut self`, and `Self`) and constrain generic type parameters (`def f[T: Printable + Measurable](x: T)`, `struct Box[T: Printable]`). Bounds are verified at monomorphization time with zero runtime overhead.
- **`impl` blocks & interface implementations**: Group methods and associated functions (`def new(...) -> Type`, `def m(self)`, `def m(mut self, ...)`) for a struct or enum inside contextual `impl Type ... end` or generic `impl Type[T: Bound] ... end` blocks (100% compatible with standalone `def Type.method(...)`). Use `impl Interface for Type ... end` (or `impl Interface for Type[T] ... end`) to verify at compile time that `Type` satisfies every method signature of `Interface` right at the implementation site.

---

## 9. Builtins

| Builtin | Signature (conceptual) | Behavior |
|---------|------------------------|----------|
| `print(x)` | `(int\|i64\|u8\|usize\|float\|bool\|str) -> void` | print value and a newline |
| `len(a)` | `([T]\|str\|{K: V}) -> int` | array, string, or dict length |
| `assert(cond)` | `(bool) -> void` | if `cond` is false, print a message and exit with code `1` |
| `str(x)` | `(int\|i64\|u8\|usize\|float\|bool\|str) -> str` | convert value to string (`%g` for float) |
| `int(x)` | `(str\|u8\|usize\|i64\|float\|bool\|int) -> int` | convert or parse 32-bit integer |
| `i64(x)` | `(int\|i64\|u8\|usize\|float\|bool\|str) -> i64` | convert or parse signed 64-bit integer |
| `float(x)` | `(int\|i64\|u8\|usize\|float\|str) -> float` | convert or parse 64-bit float |
| `dlopen` / `dlsym` / `dlclose` | see **3.3** | dynamic library lookup |
| `raw_call*` family | see **3.3** | indirect C cdecl calls through `ptr` |

---

## 10. Runtime / ABI notes

- Entry point is LLVM `@main` returning `i32`
- Uses libc: `printf`, `malloc`, `memcpy`, `strlen`, `strcmp`, `snprintf`, `atoi`, `exit`
- Target triple is left unset so `clang` selects the host triple
- No garbage collector; all managed allocations (arrays, dicts, string ops, f-strings, `lib.str`/`lib.os`) route through the runtime allocator (`mylang_mem.c`). Use explicit `.free()` on `[T]` / `{K: V}` (e.g. `defer xs.free()`), or scoped bump arenas via `import lib.mem` (`mem.arena_push()`, `defer mem.arena_pop()`, `mem.arena_reset()`, `mem.persist_str(s)`) with `mem.live_allocs()` / `mem.live_bytes()` tracking for zero-leak deterministic memory management
- `extern def` calls are unchecked FFI: wrong signatures or calling conventions can crash

### 10.1 WebView2 (`lib.webview`)
`lib.webview` dynamically loads Microsoft Edge WebView2 on Windows with **zero SDK/NuGet dependencies and zero bundled DLLs** (tries `WebView2Loader.dll` or a custom path via `WebView.set_loader_path`, then falls back to direct Evergreen WebView2 Runtime registry discovery -> `EmbeddedBrowserWebView.dll`; non-Windows platforms compile clean stubs with `WebView.is_available() == false`):

- **Discovery**: `WebView.is_available() -> bool`, `WebView.runtime_version() -> str`, `WebView.set_loader_path(path)`
- **Lifecycle**: `WebView.create(title, width, height, user_data_dir)`, `WebView.attach(parent_hwnd, x, y, w, h, user_data_dir)`, `WebView.from_handle(h)`, `wv.is_valid()`, `wv.run()`, `wv.pump() -> int`, `wv.step() -> bool`, `wv.destroy()`
- **Navigation & Settings**: `wv.navigate(url)`, `wv.set_html(html)`, `wv.reload()`, `wv.go_back()`, `wv.go_forward()`, `wv.url()`, `wv.title()`, `wv.set_bounds(x, y, w, h)`, `wv.set_zoom(factor)`, `wv.set_devtools(enabled)`, `wv.set_context_menu(enabled)`
- **JS Interop & RPC**: `wv.add_init_script(js)`, `wv.eval(js)`, `wv.eval_async(js, fn(str))`, `wv.post_message(json)`, `wv.on_ready(fn())`, `wv.on_message(fn(str))`, `wv.on_title_changed(fn(str))`, and `wv.bind(name, fn(str) -> str)` (auto-injects `window.mylang.invoke(name, payload)` returning a JS `Promise`)
- **`lib.gui` Embedding**: `win.add_webview(width, height, stretch, stretch_h, user_data_dir) -> WebViewPanel` with automatic `WM_SIZE` reflow and `panel.handle()` / `panel.widget()` (see `examples/webview_hello.myl` and `examples/webview_gui_embedded.myl`)

### 10.2 User / Custom Win32 Controls (`lib.gui`)
`lib.gui` supports embedding both pre-registered/third-party Win32 control classes (e.g., `SysLink`, `RICHEDIT50W`, `Scintilla`) and user-registered window classes with full layout, `stretch` / `stretch_h`, DPI scaling, and `WM_SIZE` reflow:

- **Class & DLL Registration**: `gui.register_class(name, wndproc: int_to_ptr(0), bg_color: "", cursor: "arrow", double_clicks: false) -> bool` (`bg_color: "none"` disables background erase for flicker-free custom painting), `gui.unregister_class(name) -> bool`, `gui.is_class_registered(name) -> bool`, `gui.load_control_dll(dll_name) -> bool`, `gui.def_wndproc(hwnd, msg, wp, lp) -> i64`, `gui.def_subclass_proc(hwnd, msg, wp, lp) -> i64`, `gui.hwnd_user_data(hwnd) -> ptr`, `gui.hwnd_set_user_data(hwnd, data)`
- **Creation**: `win.add_custom(class_name, text, width, height, x, y, style, ex_style, stretch, stretch_h) -> CustomControl`
- **`CustomControl` Methods**: `is_valid()`, `hwnd()`, `widget()`, `width()`, `height()`, `text()`, `set_text(s)`, `set_visible(v)`, `set_enabled(v)`, `focus()`, `send_msg(msg, wp, lp)`, `post_msg(msg, wp, lp)`, `invalidate(erase)`, `set_user_data(p)`, `user_data()`, `subscribe_msg(msg)`, `subscribe_msgs(msgs)`, `unsubscribe_msg(msg)`, `subclass(subproc: int_to_ptr(0)) -> bool`, `unsubclass() -> bool`, `create_caret(w, h)`, `set_caret_pos(x, y)`, `show_caret(show)`, `destroy_caret()`, `set_scroll_info(vertical, min, max, page, pos)`, `scroll_track_pos(vertical)`
- **Retained Double-Buffered Frames (`CustomControl`)**: `set_font(family, size, bold, ligatures)`, `set_ligatures(enabled)`, `char_width()`, `line_height()`, `begin_frame()`, `frame_fill_rect(...)`, `frame_draw_rect(...)`, `frame_draw_line(...)`, `frame_fill_circle(...)`, `frame_text_at(...)`, `frame_clip(...)`, `frame_clear_clip()`, `end_frame()` (zero-`WndProc` cached-font `TextOutW` replay on `WM_PAINT`, with dynamic `usp10.dll` Uniscribe OpenType `calt`/`liga` shaping when `ligatures: true`)
- **Capture, Cursor & Caret Helpers**: `ctrl.set_capture()`, `gui.release_capture()`, `ctrl.set_cursor(cursor)` (`"arrow"`, `"ibeam"`, `"hand"`, `"sizewe"`, `"sizens"`, `"sizeall"`, `"wait"`, `"cross"`), `ctrl.create_caret(w, h)`, `ctrl.set_caret_pos(x, y)`, `ctrl.show_caret(show)` (idempotent), `ctrl.destroy_caret()`; plus `win.confirm_save(title, message) -> int` (`1` Save, `0` Don't Save, `-1` Cancel)
- **Event Routing**: `win.on_notify(ctrl, fn(code: int, wp: i64, lp: i64))` (parent `WM_COMMAND` / `WM_NOTIFY`), `win.on_msg(ctrl, msg, fn(wp: i64, lp: i64))` (per-message handler with auto-subscribe, auto-subclass on pre-registered Win32 classes, automatic `WM_GETDLGCODE` dialog-key capture when subscribing to `WM_CHAR`/`WM_KEYDOWN`, click-to-focus on `WM_LBUTTONDOWN`, and hover `WM_MOUSEWHEEL` routing), and `win.on_custom_msg(ctrl, fn(msg: int, wp: i64, lp: i64))` (catch-all; see `examples/gui_custom_control.myl`)
- **Double-Buffered `PaintContext` & Win32 Helpers**: `gui.begin_paint(hwnd) -> PaintContext` (`width`, `height`, `hdc`, `set_font`, `char_width`, `line_height`, `fill_rect`, `draw_rect`, `fill_round_rect`, `draw_line`, `draw_text`, `draw_text_at`, `set_clip`, `clear_clip`, `end_paint`), common `gui.WM_*` (including `WM_CAPTURECHANGED`) / `gui.SB_*` / `gui.WS_*` / `gui.WS_EX_*` constants, `gui.loword`/`hiword`/`lparam_x`/`lparam_y`/`make_lparam`/`wheel_delta`/`is_ctrl_down`/`is_shift_down` (see `examples/gui_custom_paint.myl`, `examples/mylang_editor.myl`, and `lib/mylang_syntax.myl` for `GapBuffer`, `UndoStack`, `EditorTheme`, `EditorConfig`, and incremental syntax coloring)
- **Manual Layout, Context Menus & Translucent Overlays (Docking)**: `widget.set_bounds(x, y, w, h)` / `ctrl.set_bounds(x, y, w, h)` (opts a widget out of auto-layout and positions it via `SetWindowPos` / `DeferWindowPos`), `win.begin_layout_batch(count)` / `win.end_layout_batch()` (atomic `BeginDeferWindowPos` / `EndDeferWindowPos`), `win.cursor_client_x()` / `win.cursor_client_y()` (DPI-unscaled client cursor coordinates), `win.popup_menu(items, x, y) -> int` (`|`-separated labels, `-` separator, `~` disabled prefix), and click-through layered overlays `win.overlay_begin()`, `win.overlay_fill_rect(x, y, w, h, color, alpha)`, `win.overlay_draw_rect(x, y, w, h, color, alpha, thickness)`, `win.overlay_end()`, `win.overlay_hide()` (`UpdateLayeredWindow` 32-bit premultiplied BGRA)

---

## 11. Compiler interface

```text
mylangc build <file.myl> -o <out.exe> [--emit-ir <out.ll>] [--gui] [--debug]
mylangc ir <file.myl> [-o <out.ll>]
mylangc run <file.myl> [-- args...]
mylangc check <file.myl>
```

- `build` / `ir`: compile the entry file and its import graph (`--gui` sets Windows GUI subsystem; `--debug` links `src/runtime/mylang_debug.c` and instruments user functions with line-stepping, call stack, and local variable inspection when launched with `MYLANG_DEBUG=1`)  
- `run`: compile to a temp executable, forward any arguments after `--` (or trailing program arguments) to `sys.args()`, execute it, and propagate the process exit code (program stdout/stderr pass through)
- `check`: parse, resolve imports, and typecheck only (prints `ok` on success)

Pipeline: lex → parse → (resolve imports) → monomorphize → typecheck/infer → emit LLVM IR → LLVM verify → `clang -O2` link.

Compiler errors use `file:line:col` with a source line and caret when source is available (parse, lex, and typecheck paths).

Environment:

- `MYLANG_CLANG` — path to `clang` used for IR verify and linking
- `MYLANG_LDFLAGS` — extra linker flags appended after `link "…"` entries (whitespace-separated; use `"quoted paths"` for spaces)

---

## 12. Explicit non-goals (current)

Not implemented (document when added):

- Classes / inheritance
- Runtime dynamic dispatch / vtables (compile-time monomorphized generics with `interface` bounds are supported)
- Sets
- Exceptions
- Package manager

---

## 13. Changelog

### 0.77.0

- **Standard library additions (`lib/ws.myl`, `lib/bin.myl`, `lib/alloc.myl`, `lib/bits.myl`, `lib/ringbuf.myl`, `lib/mmap.myl`, `docs/STDLIB.md`)**:
  - Added Windows PE/COFF binary inspector CLI `examples/pe_inspect.myl` and native Win32 GUI `examples/pe_studio.myl` (zero-copy `mmap` + `bin` + `gui`: DOS/COFF/Optional headers, COFF `/N` section names, Data Directories, sortable Sections/Imports/Exports, forwarder detection, and interactive Hex Viewer).
  - Added portable Win32/POSIX memory-mapped file and virtual memory module `mmap` (`lib/mmap.myl`, `src/runtime/mylang_mmap.c`): `MmapFile` (`open_readonly`, `open_rw`, `open_cow`, `create`, `read_u8`/`write_u8`/`write_bytes`, `to_bytes`, `flush`, idempotent `close`/`free`) and `VMem` (`vmem_alloc`, `protect`, `protect_range` with `PROT_NONE`/`PROT_READ`/`PROT_WRITE`/`PROT_EXEC`/`PROT_RW`/`PROT_RX`/`PROT_RWX` and instruction-cache flush for JITs), plus golden test `tests/golden/mmap_basic.myl`.
  - Added pure-Mylang bit-manipulation module `bits` (`rotl32/64`, `rotr32/64`, `popcnt32/64`, `clz32/64`, `ctz32/64`, `reverse32/64`, `bswap16/32/64`, `is_pow2`/`next_pow2`, bitfield `extract`/`insert`, and heap-backed `BitSet` with `first_set`/`first_clear`/`and_with`/`or_with`/`xor_with`) and circular buffer module `ringbuf` (`RingBuf` with two-chunk wrap-around `memcpy`, `write_ptr`/`read_into_ptr`, `peek`, `find_byte`, plus `I64RingBuf`), with golden tests `tests/golden/bits_basic.myl` and `tests/golden/ringbuf_basic.myl`.
  - Added pure-Mylang deterministic low-level allocator module `alloc` (`BumpArena` with true hardware alignment, `alloc_array`/`alloc_bytes`, & `mark`/`restore`/`reset`; `PoolAllocator` with `pool_aligned`, `is_allocated`, & double-free/alignment guards; `FreeListAllocator` with in-place/copy `realloc`, `block_size`, `largest_free`, block splitting, address-order bidirectional coalescing, and magic/double-free guards) and golden test `tests/golden/alloc_basic.myl`.
  - Added pure-Mylang RFC 6455 WebSocket client/server module `ws` (`ws://`/`wss://`, split `UpgradeRequest` handshakes with `accept`/`reject` & subprotocol negotiation, `ConnectOptions`, `recv_timeout`, `send_frame`/`send_ping_bytes`/`send_pong_bytes`, UTF-8/control-frame/minimal-length validation, and mutex-locked writes), example `examples/ws_echo.myl`, and golden test `tests/golden/ws_basic.myl`.
  - Added pure-Mylang low-level binary module `bin` (heap-backed `ByteWriter` with `data_ptr`/`patch_*`, bounded zero-copy `ByteReader` with `sub_reader`/`slice`/`read_until`/`read_utf16le`/`reader_from_ptr`, LE/BE integers, IEEE-754 `f32`/`f64`, ULEB128/SLEB128, `bswap16/32/64`, MSB & LSB `BitReader`/`BitWriter`, `crc32`/`adler32`/`fnv1a64`, `to_hex`/`from_hex`, and `hexdump`) and golden test `tests/golden/bin_basic.myl`.

- **`impl` blocks & interface implementations (`src/ast.hpp`, `src/parser.cpp`, `src/driver.cpp`, `src/monomorph.cpp`)**:
  - Added contextual `impl Type ... end` and generic `impl Type[T: Bound] ... end` blocks to group `self` / `mut self` methods and associated functions (`Type.new(...)`) on structs and enums while keeping standalone `def Type.method(...)` syntax and identifiers named `impl` 100% compatible.
  - Added `impl Interface for Type ... end` (and `impl Interface for Type[T] ... end`) with immediate compile-time verification against all required `interface` method signatures.
- **Dynamically-loaded WebView2 module (`lib/webview.myl`, `src/runtime/mylang_webview.c`, `src/runtime/webview2_abi.h`, `src/runtime/gui/gui_webview.c`)**:
  - Added `lib.webview` with zero-SDK two-tier dynamic loading on Windows (`WebView2Loader.dll` or direct Evergreen WebView2 Runtime registry discovery -> `EmbeddedBrowserWebView.dll`) and clean unavailable stubs on non-Windows platforms.
  - Exposes `WebView.is_available()`, `WebView.runtime_version()`, `WebView.set_loader_path(path)`, `WebView.create(...)`, `WebView.attach(parent_hwnd, ...)`, `WebView.from_handle(h)`, navigation (`navigate`, `set_html`, `reload`, `go_back`, `go_forward`, `url`, `title`), JS bridge (`add_init_script`, `eval`, `eval_async`, `post_message`, `on_message`, `on_ready`, `on_title_changed`, and Promise-based `bind(name, fn(str) -> str)` RPC via `window.mylang.invoke(...)`), settings (`set_bounds`, `set_zoom`, `set_devtools`, `set_context_menu`), startup command queueing, and `run()` / `pump()` / `step()` / `destroy()`.
  - Integrated `win.add_webview(...) -> WebViewPanel` into `lib.gui` with automatic `WM_SIZE` reflow (`stretch`, `stretch_h`, splitters, tabs, DPI scaling) and `panel.handle()` / `panel.widget()`.
- **User / Custom Win32 Controls (`lib/gui.myl`, `src/runtime/gui/gui_custom.c`)**:
  - Added `gui.register_class(...)`, `gui.unregister_class(...)`, `gui.is_class_registered(...)`, `gui.load_control_dll(...)`, `gui.def_wndproc(...)`, `gui.def_subclass_proc(...)`, `gui.hwnd_user_data(...)`, `win.add_custom(...) -> CustomControl` (`is_valid`, `hwnd`, `width`, `height`, `text`/`set_text`, `set_visible`/`set_enabled`/`focus`, `send_msg`/`post_msg`, `invalidate`, `set_user_data`/`user_data`, `subscribe_msg`/`subscribe_msgs`/`unsubscribe_msg`, `subclass`/`unsubclass`), `win.on_notify(...)`, `win.on_msg(...)` (auto-subscribing + auto-subclassing), `win.on_custom_msg(...)`, flicker-free double-buffered `gui.begin_paint(hwnd) -> PaintContext`, `WM_*`/`WS_*` constants, bit-packing helpers (`loword`/`hiword`/`lparam_x`/`lparam_y`/`make_lparam`), and examples (`examples/gui_custom_control.myl`, `examples/gui_custom_paint.myl`).

- **String literals (`src/lexer.cpp`, `src/parser.cpp`)**:
  - Added raw strings (`r"..."`, `r'...'`), triple-quoted multiline strings (`"""..."""`, `'''...'''`, `r"""..."""`, `f"""..."""`, `rf"..."` / `fr"..."`) with automatic `\r\n` → `\n` normalization, and `\xNN` / `\uNNNN` / `\u{H...}` UTF-8 escapes.
  - Turned unknown escape sequences and unescaped newlines in single-line strings into compile-time lex errors.
  - Fixed f-string lexer quote tracking inside `{...}` so braces inside nested string literals (`f"{s.replace("}", "!")}"`) balance properly, and added compile-time constant folding for `"a" + "b"` string literal concatenation.
- **`mylangc run` argument forwarding**: `mylangc run <file.myl> [-- args...]` forwards trailing arguments directly to the compiled program (`sys.args()`), with proper Windows/POSIX quoting and exit-code propagation.
- **Postfix, parser & collection ergonomics**:
  - Multiline `.method()` chaining (`expr\n  .method()`).
  - Augmented field/index assignment (`self.val += n`, `arr[i] += 1`, etc.).
  - Indexed array method calls (`grid[0].push(...)`, `grid[0].len()`, `grid[0].pop()`, `grid[0].clear()`, `grid[0].free()`) with nested `[[T]]` element-type propagation.
  - Built-in `.clear()` on arrays (`[T]`) and dicts (`{K: V}`).
- **Aliased & selective imports**:
  - `import lib.str as s` (and `import "file.myl" as alias`) for file-scoped module aliases.
  - `from lib.path import join, basename as base_name` (including parenthesized multiline lists) with compile-time missing-symbol validation and zero global namespace pollution.
- **`mut` reference parameters & `mut self` methods**:
  - Contextual `mut` modifier on function and method parameters (`def bump(mut x: int)`, `def Counter.inc(mut self, n: int)`) passed by pointer for in-place mutation, with compile-time lvalue checking.
- **Shared mutable closure captures**:
  - Local variables captured by closures and mutated (in any closure or enclosing scope) are automatically heap-boxed so closures and enclosing scopes share mutable state seamlessly (scalars, structs, arrays) without manual wrapper boxes.
- **Lightweight `interface` constraints for generics**:
  - Contextual `interface Name ... end` declarations and generic bounds (`def f[T: Printable + Measurable](x: T)`, `struct Box[T: Printable]`) checked at monomorphization time (including builtin `.len()`/`.clear()` methods).

### 0.76.0

- Upgraded **2D Canvas Control** (`Canvas` in `src/runtime/gui/gui_canvas.c`, `lib/gui.myl`):
  - **Viewport, Sizing & Editing Ergonomics**: Added `Canvas.width()`, `Canvas.height()`, `Canvas.set_bg(bg)`, `Canvas.cmd_count()`, `Canvas.pop()`, `Canvas.truncate(count)`, `Canvas.set_zoom_limits(min_zoom, max_zoom)`, `Canvas.fit_to_content(padding, fire)`, `screen_to_world_x/y`, `world_to_screen_x/y`, and `fire: bool` support on `set_view()` / `reset_view()`.
  - **Typed Input Wiring & Modifiers**: Added `Window.on_mouse_down(canvas, cb)`, `Window.on_canvas_double_click(canvas, cb)`, `Canvas.mouse_button()` (`1=left`, `2=right`, `3=middle`), `Canvas.mouse_modifiers()` (`1=Shift`, `2=Ctrl`, `4=Alt`), plus `simulate_mouse_down/move/up` helpers.
  - **Text Layout, Measurement & Clipping**: Extended `draw_text` with `align` (`"left"` / `"center"` / `"right"`), `valign` (`"top"` / `"middle"` / `"bottom"`), and `font` family; added `measure_text_width()` / `measure_text_height()`, plus `clip_rect(x, y, w, h)` and `reset_clip()` integrated with `save()` / `restore()`.
  - **Alpha/RGBA, Filled Pie Arcs & Supersampled Export**: Added `#RRGGBBAA` color parsing and `set_alpha(alpha)` (routed through GDI+ with antialiasing when translucent), `fill` support on `draw_arc(...)` for pie/wedge slices, adaptive corner tessellation in `draw_rounded_rect`, and 2× internal supersampling + optional `scale` multiplier on `save_png(path, scale)` / `save_bmp(path, scale)`.
- Updated `examples/gui_explorer.myl` Canvas tab and expanded `tests/golden/gui_demo.myl`.

### 0.75.0

- Upgraded **HTML Lite Control** (`HtmlView` in `src/runtime/gui/gui_html.c`, `lib/gui.myl`):
  - **Local File Loading & Base Dir**: Added `hv.set_file(path) -> bool` (UTF-16 Win32 safe, auto-sets `base_dir` to the file's parent directory for relative `<img src="...">` resolution) and `hv.set_base_dir(dir)`.
  - **Theme CSS & Streaming**: Added persistent user/theme stylesheet `hv.set_css(css)` (applied before document `<style>` / inline styles) and `hv.append_html(fragment)` (preserves scroll position).
  - **Zoom & Interactive Shortcuts**: Added `hv.set_zoom(pct)` (`50..300`), `hv.zoom()`, plus `Ctrl+Wheel`, `Ctrl+Plus`/`Ctrl+Minus`, and `Ctrl+0` zoom shortcuts.
  - **Complete Find, Scroll & Selection APIs**: Added `hv.find_prev()`, `hv.find_match_count()`, `hv.find_active_index()`, `hv.scroll_y()`, `hv.scroll_x()`, `hv.scroll_to_x(x)`, `hv.scroll_to_bottom()`, `hv.select_all()`, and `hv.clear_selection()`.
  - **Metadata & Plain Text**: Captures `<title>...</title>` via `hv.title()`, exposes `hv.hovered_link()`, and adds `hv.plain_text()`.

### 0.74.0

- Upgraded **Mylang FFI** (`src/parser.cpp`, `src/types.cpp`, `src/codegen.cpp`, `src/runtime/mylang_rt.c`, `lib/c_rt.myl`, `lib/ffi.myl`):
  - **New compiler FFI builtins**: `load_u16`/`store_u16`, `load_i16`/`store_i16`, `load_i64`/`store_i64`, `load_f32`/`store_f32`, `ptr_diff(a, b) -> i64`, `alignof(T) -> usize`, `offsetof(Struct, field) -> usize`, and `dlerror() -> str`.
  - **Platform-conditional linking**: `link "arg" if windows` / `linux` / `macos` / `unix` in `src/parser.cpp` for cross-platform FFI wrapper modules.
  - **Win32 UTF-16 `dlopen` & thread-local `dlerror()`**: `mylang_dlopen` now uses `LoadLibraryW` on Windows with `FormatMessageW` diagnostics (`dlerror()` on POSIX).
  - **New `lib/ffi.myl`**: `ffi.open(path)` / `ffi.open_self()` -> `LibResult` (`Lib.sym`, `Lib.has`, `Lib.close`), safe managed copies `ffi.copy_str(p)`, `ffi.copy_str_n(p, max_len)`, `ffi.bytes_copy(p, n)`, UTF-16 `ffi.to_wide(s)` / `ffi.from_wide(wp)`, and `alloc`/`calloc`/`realloc`/`free_ptr`/`zero`/`copy`/`move`/`cmp`/`c_strlen`.
  - **Expanded `lib/c_rt.myl`**: added `calloc`, `realloc`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, and `strncmp`.
  - Added golden test `tests/golden/ffi_v74_demo.{myl,out}` (90 CTests total).

### 0.73.0

- Added **`lib.zip`** (`src/runtime/mylang_zip.c`, `lib/zip.myl`) — zero-dependency ZIP archive reader/writer, RFC 1951 DEFLATE/INFLATE, and RFC 1952 GZIP runtime:
  - Full RFC 1951 INFLATE (stored, fixed Huffman, dynamic Huffman) and LZ77 + fixed Huffman DEFLATE (`level 0..9`, automatic fallback to STORE for incompressible data), plus IEEE 802.3 CRC-32 (`zip.crc32`, `zip.crc32_text`) and RFC 1952 GZIP (`zip.gzip`, `zip.gunzip`, `zip.gzip_text`, `zip.gunzip_text`).
  - `ZipArchive` (`zip.open`, `zip.from_bytes`) with `count`, `is_empty`, `names`, `files`, `entries`, `entries_in`, `has`, `stat`, `comment`, `read_text`, `read_bytes`, `read_lines`, `extract_entry`, `extract_all`, `extract_matching`, `verify`, `total_size`, `total_compressed_size`, `compression_ratio`, `summary`, `set_max_entry_size`, and built-in Zip-Slip protection.
  - `ZipWriter` (`zip.writer`, `zip.writer_from`) with `set_level`, `set_comment`, `count`, `has`, `add_bytes`, `add_text`, `add_dir_entry`, `add_file`, `add_dir`, zero-recompression `copy_from(arc, exclude_name)`, `to_bytes`, and `save` (Win32 UTF-16 file I/O + thread-local error buffer).
  - One-shot helpers: `zip.pack_dir`, `zip.pack_files`, `zip.unpack`, `zip.list`, `zip.read_text`, `zip.read_bytes`, and `zip.is_zip`.
  - Registered new golden test `tests/golden/zip_demo.{myl,out}` (89 CTests total).

### 0.72.0

- Upgraded **`lib.csv`** (`src/runtime/mylang_csv.c`, `lib/csv.myl`):
  - **Excel UTF-8 BOM & Thread-Safe Errors**: Stripped leading UTF-8 BOM (`\xEF\xBB\xBF`) in `mylang_csv_parse` and `mylang_csv_sniff_delim`, and made `g_csv_err` thread-local (`_Thread_local` / `__declspec(thread)`)
  - **Header Queries, Typed Getters & Column Extraction**: Added `doc.data_rows()`, `doc.is_empty()`, `doc.col_index(name)`, `doc.has_column(name)`, `doc.get_by(row, col_name)`, typed cell readers (`get_int`, `get_i64`, `get_float`, `get_bool`, `get_by_int`, `get_by_float`, `get_by_bool`), and `doc.column(col)` / `column_by(name)` / `column_floats(name)`
  - **Mutation, Sorting, Filtering, Sniffing & Table Preview**: Added `doc.set(r, c, val)`, `doc.remove_row(r)`, `doc.add_row_map(m)`, `doc.find_rows(col, val)`, stable in-place `doc.sort_by(col, numeric, desc)`, `doc.filter_eq(col, val) -> CsvDoc`, `doc.stringify_with(delim)`, `doc.save_file(path)`, `csv.parse_tsv_file(path)`, `csv.sniff_delimiter(text)` / `parse_auto` / `parse_file_auto`, and `doc.to_table(max_rows)`

### 0.71.0

- Upgraded **`lib.plot`** (`src/runtime/gui/gui_canvas.c`, `lib/plot.myl`):
  - **Headless Vector Export**: Added `Chart.to_svg(width, height) -> str`, `Chart.save_svg(path, width, height) -> bool`, and one-shots `plot.save_line_svg` / `plot.save_bar_svg` (XML-escaped, self-contained SVG with zero GUI window required)
  - **Axis Limits, Dark Theme & Categorical Labels**: Added `Chart.set_x_lim` / `set_y_lim`, `dark: bool` theme & `subtitle: str` (on `plot.chart(...)` and `set_dark` / `set_subtitle`), `Chart.show_values(bool)`, `Chart.set_x_labels([str])`, and `Chart.add_bar_named(label, categories, ys)`
  - **New Chart Types, Annotations & Polish**: Added `Chart.add_area`, `Chart.add_histogram` (+ `plot.histogram`), `Chart.add_line_y`, `Chart.add_hline` / `add_vline` dashed reference lines, `Chart.series_count()`, `markers: bool` toggle with auto-hide on dense series (`n > 40`), NaN/Inf filtering, 10-color palette, and compact `k`/`M`/`B` tick formatting

### 0.70.0

- Upgraded **`lib.args`** (`lib/args.myl`):
  - **Multi-Value Options & Flag Counting**: Added `Parser.multi_option()`, `Parsed.get_all(name) -> [str]`, and automatic occurrence counting via `Parsed.count(name) -> int` (e.g. `-vvv` -> `3`)
  - **Validation, Env Fallbacks & Zero-Boilerplate Exit**: Added `Parser.required_option()`, `Parser.env_option(long, short, env_var, default, help)` (`CLI > ENV > default`), `Parser.option_choices(long, short, default, choices, help)`, `Parser.version(ver)` (`-V`/`--version` -> `version_requested`), `Parser.parse_or_exit()` / `parse_os_or_exit()`, and `defer out.free()` in `parse_os()`
  - **Subcommands, Positionals, Typo Hints & Aligned Help**: Added `Parser.subcommand()` (`Parsed.subcommand`, `has_subcommand()`, `subcommand_args()`), `Parser.positional(name, help, required)`, negative-number positional handling (`-5`), `"did you mean ...?"` typo suggestions via `mylang_str_levenshtein`, column-aligned `usage()` with `Commands:`/`Arguments:`/`Options:` sections, `Parsed.pos_all()`, `Parsed.pos_or()`, `Parsed.get_bool()`, and `Parser.free()`/`Parsed.free()`

### 0.69.0

- Upgraded **`lib.fs`** (`src/runtime/mylang_rt.c`, `lib/fs.myl`):
  - **Windows UTF-16 Runtime & Thread-Safe Errors**: Upgraded all `mylang_fs_*` operations to UTF-16 `_wfopen` / `_wremove` / `MoveFileExW` / `CreateFileW` on Windows (fixing non-ASCII paths across `lib.fs`, `lib.json`, `lib.toml`, and `lib.csv`), made `g_mylang_fs_errno` thread-local (`_Thread_local` / `__declspec(thread)`), and added streaming fallback in `mylang_fs_read_bytes()` for non-seekable streams
  - **Core File & Atomic Operations**: Added `fs.copy` / `try_copy` (64 KiB buffered), `fs.rename` / `try_rename` (atomic overwrite via `MoveFileExW` on Windows), `fs.write_text_atomic` / `fs.write_u8_atomic`, `fs.try_remove`, `fs.touch`, `fs.truncate`, `fs.append_u8` / `try_append_u8`, `fs.write_text_mkdir`, `fs.create_temp_file`, `fs.is_empty`, and `fs.same_content` (16 KiB streaming compare)
  - **Text/Line Helpers & Streaming `File` Struct**: Added `fs.read_text_or`, `fs.read_lines` / `try_read_lines`, `fs.write_lines` / `try_write_lines`, `SEEK_SET`/`SEEK_CUR`/`SEEK_END` constants, `fs.open_file` -> `OpenResult` (`struct File` with `is_open`, `eof`, `read_line`, `read_bytes`, `read_all`, `write_str`, `write_line`, `write_u8`, signed 64-bit `seek`/`tell`, `flush`, `close`), and scoped `fs.with_file(path, mode, fn(File) -> void)`

### 0.68.0

- Upgraded **`lib.sys`** (`src/runtime/mylang_stdlib.c`, `lib/sys.myl`):
  - **Windows UTF-16 `executable()` & `args()`**: Upgraded `mylang_sys_executable()` to `GetModuleFileNameW` with dynamic golden-ratio buffer growth (up to 32 KiB) and parsed `GetCommandLineW()` into UTF-8 `argv` in `mylang_init_args()` so non-ASCII paths and CLI arguments round-trip cleanly on Windows (zero extra link flags)
  - **Standard Streams & Terminal Helpers**: Added `sys.is_tty_stderr()`, `sys.read_line()`, `sys.read_lines_stdin()`, `sys.read_bytes_stdin() -> [u8]`, `sys.write_bytes(data)` / `sys.ewrite_bytes(data)`, `sys.term_cols()` / `sys.term_rows()` / `sys.term_size() -> TermSize`, and `sys.enable_ansi()` (Win32 `ENABLE_VIRTUAL_TERMINAL_PROCESSING`); increased `read_all_stdin` chunk size to 4096 bytes
  - **Runtime Introspection, CLI & Lifecycle Helpers**: Exposed `mylang_mem.c` allocator counters (`sys.live_allocs()`, `sys.live_bytes()`, `sys.total_allocs()`, `sys.arena_used()`, `sys.arena_depth()`, `sys.mem_stats() -> MemStats`); added `sys.version_info() -> VersionInfo`, `sys.is_64bit()`, `sys.platform_triple()`, `sys.script_args()`, `sys.program_name()`, `sys.uptime_ms()`, `sys.abort()`, `sys.ensure(cond, msg)`, `sys.unreachable(msg)`, `sys.todo(msg)`, and LIFO `sys.atexit(fn() -> void) -> bool`

### 0.67.0

- Upgraded **`lib.os`** (`src/runtime/mylang_stdlib.c`, `lib/os.myl`):
  - **Windows UTF-16 OS Runtime**: Upgraded `env`, `set_env`, `unset_env`, `cwd`, `chdir`, `temp_dir`, and `home_dir` to UTF-16 Win32 APIs (`GetEnvironmentVariableW`, `SetEnvironmentVariableW` + `_wputenv_s`, `_wgetcwd`, `_wchdir`, `GetTempPathW`) for full Unicode support
  - **Environment Enumeration, Expansion & Typed Readers**: Added `os.env_keys() -> [str]`, `os.env_all() -> {str: str}`, `os.expand_env(s)` (`$VAR`, `${VAR}`, `${VAR:-default}`, `$$`), `os.env_int(name, default)`, and `os.env_bool(name, default)`
  - **High-Res Clocks, System Introspection & CLI Helpers**: Added `os.clock_us()` / `os.clock_ns()` (`QueryPerformanceCounter` on Win32 / `CLOCK_MONOTONIC` on POSIX), `os.hostname()`, `os.username()`, `os.config_dir()`, `os.cache_dir()`, `os.is_windows()` / `os.is_linux()` / `os.is_macos()`, `os.total_memory_mb()`, `os.avail_memory_mb()`, `os.is_tty()`, `os.supports_color()`, `os.prompt(msg)`, and `os.with_cwd(dir, f)`

### 0.66.0

- Upgraded **`lib.str`** (`src/runtime/mylang_stdlib.c`, `lib/str.myl`):
  - **$O(N)$ `join`, `split` & Mutable `StringBuilder`**: Rewrote `str.join` (via `StringBuilder`) and `str.split` (via `find_from`) from $O(N^2)$ to $O(N)$; added `str.builder(cap: int = 64) -> StringBuilder` (`append`, `append_line`, `append_int`, `append_i64`, `append_float`, `append_byte`, `len`, `is_empty`, `clear`, `to_str`, `free`) with golden-ratio buffer growth
  - **Trimming, Searching, Splitting, Padding & Parsing**: Added `trim_left`, `trim_right`, `trim_chars`, `strip_prefix`, `strip_suffix`, `find_from`, `rfind`, `count`, `replace_n`, `replace_first`, `lines`, `split_whitespace`, `split_n`, `split_once`, `repeat`, `pad_left`, `pad_right`, `center`, UTF-8-safe `reverse`, `parse_int`, `parse_int_or`, `parse_i64_or`, `parse_i64_radix`, `parse_float_or`, and `parse_bool_or`
  - **UTF-8, Classification, Layout & Fuzzy Matching**: Added `char_len`, `is_valid_utf8`, `chars`, `char_slice`, `eq_ignore_case`, `contains_ignore_case`, `starts_with_ignore_case`, `ends_with_ignore_case`, `is_empty`, `is_blank`, `is_ascii`, `is_digit`, `is_alpha`, `is_alnum`, `is_hex`, `capitalize`, `title`, `truncate`, `indent`, `dedent`, `wrap`, and UTF-8 `levenshtein`
- Added `tests/golden/str_demo.myl` golden test

### 0.65.0

- Upgraded **`lib.path`** (`src/runtime/mylang_stdlib.c`, `lib/path.myl`):
  - **Windows UTF-16 Filesystem Runtime**: Upgraded `exists`, `is_file`, `is_dir`, `mkdir`, `rmdir`, and `list_dir` from ANSI (`_stat`/`FindFirstFileA`) to UTF-16 (`_wstat64`/`_wmkdir`/`_wrmdir`/`FindFirstFileW`) for full Unicode path and >2 GiB file support
  - **Filesystem Operations & Metadata**: Added `path.rm_all(p)` (recursive removal, safe against symlink loops), `path.resolve(p)`, `path.home_dir()`, `path.expand_user(p)`, `path.is_symlink(p)`, `path.size(p)`, `path.mtime_ms(p)`, `path.is_empty_dir(p)`, `path.list_dir_full(p)`, `path.list_files(p)`, `path.list_dirs(p)`, `path.walk_filter(root, fn(str, bool) -> bool)`, `path.glob(root, pattern)`, and `path.make_temp_dir(prefix: "mylang_")`; guarded `walk()` against symlink recursion and added `defer` cleanup on internal arrays
  - **Lexical Fixes & Fluent `Path` Wrapper**: Preserved UNC roots (`//server/share`) in `clean()`/`split()`, added case-insensitive drive comparison in `relative()` and `ignore_case: bool = false` on `has_ext()`, added `path.matches(pattern, target)` (`*`, `?`, `[...]`, `**`), `path.with_name`, `path.with_stem`, `path.is_subpath`, `path.common_prefix`, and fluent `path.of(p) -> Path` struct wrapper

### 0.64.0

- Upgraded **`lib.thread`** (`src/runtime/mylang_thread.c`, `lib/thread.myl`):
  - **Safe `Thread` Handles & Timed Join**: Replaced raw `MylangThread*` pointers with a generation-tagged refcounted handle table eliminating use-after-free on `is_done()` / double-`join()` after `join()` or `detach()`; added `Thread.join_timeout(ms) -> bool` and `Thread.id() -> i64`
  - **New Primitives (`RwLock`, `Event`, `Semaphore`, `Once`, `ThreadPool`, `AtomicBool`) & Boilerplate Reduction**: Added `thread.rwlock()` (`read_lock`, `try_read_lock`, `read_unlock`, `with_read_lock`, `write_lock`, `try_write_lock`, `write_unlock`, `with_write_lock`, `free`), manual-reset `thread.event(signaled: bool = false)` (`set`, `reset`, `is_set`, `wait`, `wait_timeout`, `free`), counting `thread.semaphore(permits)` (`acquire`, `try_acquire`, `acquire_timeout`, `release`, `with_permit`, `available`, `free`), one-time `thread.once()` (`call`, `is_done`, `free`), fixed-size `thread.pool(workers: int = 0)` (`submit`, `wait`, `wait_timeout`, `pending`, `workers`, `shutdown`, `free`), `thread.atomic_bool(initial: bool = false)` (`load`, `store`, `swap`, `cas`, `free`), `AtomicInt.inc()`/`dec()`, and `WaitGroup.wait_timeout(ms)` / `WaitGroup.spawn(f)`
  - **Channel Timeouts, Pointer Passing, Batch Drain & POSIX Monotonic Clocks**: Added `Channel.send_timeout(msg, ms)`, `send_int_timeout(v, ms)`, `recv_int_timeout_result(ms)`, `send_ptr`/`try_send_ptr`/`send_ptr_timeout`/`recv_ptr`/`recv_ptr_timeout`/`try_recv_ptr`/`recv_ptr_result`/`recv_ptr_timeout_result`/`try_recv_ptr_result` (`RecvPtrResult`), `capacity()`, and `drain()` / `drain_int()` / `drain_ptr()`; switched POSIX timed waits to `CLOCK_MONOTONIC` (where supported)

### 0.63.0

- Upgraded **`lib.process`** (`src/runtime/mylang_process.c`, `lib/process.myl`):
  - **Timeouts & Process State**: Added `Command.timeout(ms)` (kills hung child in `.output()` / `.status()` and sets `"process timed out after %d ms"`), `Child.wait_timeout(ms) -> int` (returns exit code or `-1` while still running), and `Child.is_running() -> bool`
  - **Streaming `Child` I/O**: Added `Child.read_stdout_line()`, `Child.read_stderr_line()`, `Child.try_read_stdout()`, and `Child.try_read_stderr()` for incremental line-by-line and non-blocking pipe reads
  - **Inherited-Stdio Passthrough & Discovery**: Added `Command.inherit_stdio(enabled: bool = true)`, `Command.status() -> int`, `process.run_status(program, args) -> int`, and `process.which(program) -> str` (`SearchPathW` on Windows / `PATH` scan on POSIX)
  - **Environment Control, `no_window`, UTF-16 & Thread Safety**: Added `Command.env_remove(k)`, `Command.env_clear()`, `Command.no_window(enabled: bool = true)` (`CREATE_NO_WINDOW` on Win32), and `Command.free()`; upgraded Win32 spawning and environment blocks from ANSI to UTF-16 (`CreateProcessW`, `CREATE_UNICODE_ENVIRONMENT`, `GetEnvironmentStringsW`) and made `g_proc_err` thread-local (`_Thread_local` / `__declspec(thread)`)

### 0.62.0

- Upgraded **`lib.toml`** (`src/runtime/mylang_toml.c`, `lib/toml.myl`):
  - **Typed `Toml` Struct & Fluent API**: Added `Toml` struct wrapper (`toml.wrap`, `toml.loads`, `toml.load_file`, `toml.parse_doc`, `toml.parse_doc_file`, `toml.new_table`, `toml.new_array`, `of_str`/`of_int`/`of_i64`/`of_float`/`of_bool`/`of_datetime`) with chainable methods, type predicates (`is_valid`, `is_bool`, `is_int`, `is_float`, `is_str`, `is_array`, `is_table`, `is_datetime`), typed defaults (`get_*`, `path_*`, `as_*`), `keys()`, `as_str_list`/`as_int_list`/`as_float_list`, primitive builders (`set_*`, `push_*`), `remove`, `merge`, `set_at`, `remove_at`, `pop`, `clear`, `clone`, `equals`, and `save_file`, while keeping all existing `ptr`-based functions 100% backwards-compatible (with optional `fallback` defaults on `toml.get_*`)
  - **TOML v1.0 Datetimes & Array-Aware Paths**: Added `TomlKind.DateTime` parsing/serialization for ISO-8601 offset datetimes, local datetimes (both `T` and space-separated), local dates, and local times; extended `get_path` with numeric/negative array indexing (e.g., `"plugins.-1.name"`) and added negative indexing to `at()` and `key_at()`
  - **Parser, Serializer & Safety Fixes**: Fixed `inf`/`-inf`/`nan` serialization (eliminating invalid `.0` suffix) and upgraded float precision to `%.15g`; escaped `\b`, `\f`, and `< 0x20` control characters in `toml_emit_str`; added `256` nesting depth limit, UTF-8 BOM stripping, and thread-local `g_toml_err`

### 0.61.0

- Upgraded **`lib.json`** (`src/runtime/mylang_json.c`, `lib/json.myl`):
  - **Typed `Json` Struct & Fluent API**: Added `Json` struct wrapper (`json.wrap`, `json.loads`, `json.load_file`, `json.parse_doc`, `json.parse_doc_file`, `json.new_object`, `json.new_array`, `of_str`/`of_int`/`of_float`/`of_bool`/`of_null`) with chainable methods (`get`, `at`, `path`, `keys`, `as_str_list`/`as_int_list`/`as_float_list`), typed fallback getters (`get_str`/`get_int`/`get_float`/`get_bool`, `path_str`/`path_int`/`path_float`/`path_bool`, `as_*` with defaults), type predicates (`is_valid`, `is_null`, `is_bool`, `is_number`, `is_str`, `is_array`, `is_object`), and primitive builders (`set_str`/`set_int`/`set_float`/`set_bool`/`set_null`, `push_str`/`push_int`/`push_float`/`push_bool`/`push_null`) while keeping all existing `ptr`-based functions 100% backwards-compatible
  - **DOM Mutation, Cloning, Equality & File I/O**: Added `remove`, `merge`, `set_at`, `remove_at`, `pop`, `clear`, `clone`, `equals`, `get_path`, `parse_file` (with UTF-8 BOM stripping), and `save_file`
  - **RFC 8259 & Thread-Safety Fixes**: Serializes non-finite floats (`NaN`/`Infinity`) as `null` and normalizes `-0.0` to `0`; rejects unpaired UTF-16 surrogates with a clear parse error; makes `g_mylang_json_err` thread-local (`_Thread_local` / `__declspec(thread)`)

### 0.60.0

- Upgraded **`lib.gui`** (`src/runtime/gui/`, `lib/gui.myl`):
  - **Input & Typography Essentials**: Added `password: bool = false`, `readonly: bool = false`, `family: str = ""`, and `monospace: bool = false` options on `Window.input`, `Window.textarea`, `Window.label`, and `Widget.set_font(...)` (mapping `"monospace"` to `"Consolas"` on Win32 with DPI-rescaling preservation), plus `Widget.font_family()`, `set_readonly`/`is_readonly`, and `set_password`/`is_password`
  - **Native Dialogs & Headless Safety**: Added `open_folder(title)` / `Window.open_folder`, multi-file `open_files(title, filter_desc, filter_pat) -> [str]` / `Window.open_files`, and native modal `prompt(title, message, default, password) -> str` / `Window.prompt`; added headless `if (win && !win->visible)` guards across `window_alert`, `window_confirm`, `window_open_file`, and `window_save_file`
  - **Window State & Win11 Chrome**: Added `Window.center()`, `maximize()`, `minimize()`, `restore()`, `is_maximized()`, `is_minimized()`, `set_topmost(enabled)`, `is_topmost()`, `set_dark_mode(enabled)` (dynamic `dwmapi.dll` `DwmSetWindowAttribute` 20/19, zero new link flags), and `is_dark_mode()`
  - **One-Shot Timers, Bulk Mutators & `HtmlView` Parity**: Added `Window.set_timeout(ms, cb)` / `clear_timeout(tid)`, `Widget.set_items(items, selected)`, `DataGrid.set_rows(rows)`, and `HtmlView` `focus()`, `set_tooltip`, `set_tooltip_colors`, `tooltip`, `tooltip_fg`, `tooltip_bg`
  - **Compiler Cleanliness**: Fixed `-Wsign-compare` in `src/runtime/gui/gui_html.c` so `src/runtime/mylang_rt.c` builds with 0 warnings under `clang -Wall -Wextra -Werror`

### 0.59.0

- Upgraded **`lib.http`** (`src/runtime/mylang_http.c`, `lib/http.myl`):
  - **Native HTTPS & Gzip**: Added dynamic `winhttp.dll` HTTPS client with automatic gzip/deflate decompression and zero new link flags
  - **Redirects, Chunking & Binary Safety**: Added automatic 301/302/303/307/308 redirect following, $O(N)$ incremental chunked transfer decoding, multi-value response headers, reusable value-type `Request`, and binary-safe `body_len`, `save_body`, and `download`

### 0.58.0

- Hardened & expanded **`lib.soup`** (`src/runtime/mylang_soup.c`, `lib/soup.myl`):
  - **Parser, XML & CSS4 Fixes**: Unquoted attributes now stop cleanly before `/>` (e.g. `<input type=text/>`, `<Entry id=42/>`); `set_attr`/`get_attr`/`remove_attr` and `find` preserve exact key/tag casing in XML mode; `prettify()` preserves raw `<script>`/`<style>` content without HTML-escaping and formats empty/short-leaf elements compactly on one line; `:not(...)` now supports comma-separated selector lists (e.g. `:not(.b, .c)`); CSS selectors support XML namespaces (`svg|path`, `[xlink:href]`)
  - **Doc-Scoped String Pool**: Temporary strings returned by `text()`, `text_clean()`, `get_text()`, `inner_html()`, `outer_html()`, and `prettify()` are now tracked on `MylangSoupDoc` and reclaimed automatically by `doc.free()`
  - **Ergonomics & Fragment Editing**: Added `Tag.set_html(html)`, `Tag.append_html(html)`, `Tag.set_name(name)`, `Tag.text_clean()`, `Tag.matches(selector)`, `Tag.equals(other)`, `recursive: bool = true` on `find`/`find_all`, `soup.parse_xml_file(path)`, and `Soup.save_file(path, pretty, indent)`

### 0.57.0

- Added **`lib.soup`** (`lib/soup.myl`, `src/runtime/mylang_soup.c`) — a BeautifulSoup4-inspired HTML/XML DOM parser, CSS4 selector engine, tree navigator, mutator, and serializer:
  - **Forgiving HTML5 & Case-Preserving XML Parsers**: `soup.parse(html)`, `soup.parse_xml(xml)`, and `soup.parse_file(path)` supporting HTML5 void elements, raw-text `<script>`/`<style>`/`<title>`/`<textarea>`, implicit auto-closing (`<p>`, `<li>`, `<td>`, `<th>`, `<tr>`, `<option>`), comments, CDATA, boolean attributes, and named/numeric/hex UTF-8 HTML entity decoding
  - **BS4-Style Queries, Relative Search, Regex & CSS4 Selectors**: `find`, `find_all`, `find_parent(s)`, `find_next_sibling(s)`, `find_previous_sibling(s)`, `find_regex` (backed by `mylang_regex`), `select`, and `select_one` with tag, `#id`, `.class`, multi-class, attribute operators (`[a]`, `=`, `~=`, `^=`, `$=`, `*=`, `|=`, case-insensitive `i` flag), combinators (`A B`, `A > B`, `A + B`, `A ~ B`), comma lists, `:not(...)`, `:contains(...)`, `:first-child`, `:last-child`, `:only-child`, `:first-of-type`, `:last-of-type`, `:nth-child(an+b|odd|even)`, `:nth-of-type(an+b|odd|even)`, and `:empty`
  - **Tree Navigation, Rich Mutation & Serialization**: `parent`, `parents`, `children`, `contents`, `descendants`, `next_sibling(s)`, `prev_sibling` / `previous_siblings`, `attr`, `attrs`, `classes`, `has_class`, `add_class`, `remove_class`, `toggle_class`, `text`, `get_text(sep, strip)`, `stripped_strings`, `inner_html`, `outer_html`, `prettify(indent)`, `new_tag`, `new_text`, `new_comment`, `append`, `insert`, `insert_before`, `insert_after`, `replace_with`, `wrap`, `unwrap`, `clone`, `set_attr`, `remove_attr`, `set_text`, `clear`, `extract`, `decompose`
- Added `tests/golden/soup_demo.myl` golden test

### 0.56.0

- Upgraded **HTML Lite Control** (`HtmlView` in `src/runtime/gui/gui_html.c`, `src/runtime/gui/gui_window.c`, `lib/gui.myl`):
  - **In-Page `#anchor` Navigation**: Records laid-out `id="..."` anchor offsets, auto-scrolls on matching `<a href="#id">` clicks (while still firing `on_click`), and adds `HtmlView.scroll_to_id(anchor_id: str) -> bool`
  - **CSS Visual Polish**: Added `border-radius` (GDI `RoundRect`), `border-top` / `border-right`, `vertical-align` (`top` / `middle` / `bottom` in table cells), and `line-height` (multiplier, `%`, or `px`)
  - **Input & Hover Ergonomics**: Added `Ctrl+A` select-all, `Escape` clear selection, double-click word selection (`CS_DBLCLKS` + `WM_LBUTTONDBLCLK`), `WM_MOUSEHWHEEL` horizontal touchpad/tilt-wheel scroll, and link hover highlighting (`WM_MOUSEMOVE` + `WM_MOUSELEAVE`)
  - **Programmatic Find & Highlight**: Added `HtmlView.find(query: str) -> int`, `HtmlView.find_next() -> bool`, and `HtmlView.clear_find()` with yellow/orange match highlighting and automatic scroll-to-match

### 0.55.0

- Upgraded **HTML Lite Control** (`HtmlView` in `src/runtime/gui/gui_html.c`, `lib/gui.myl`) with **Embedded CSS (`<style>...</style>`)**:
  - Parses `<style>` blocks inside `<head>` or HTML fragments (with `/* ... */` comments and `@media`/`@keyframes` at-rule skipping)
  - Supports universal (`*`), tag (`h1`, `p`, `td`), `.class`, `#id`, compound (`td.num`), multi-class (`class="ver v-new"`), comma-separated selector lists, descendant (`A B`), and direct-child (`A > B`) selectors
  - Applies rules in `(specificity, source_order)` cascade order before inline `style="..."`, supports `body` background/text styling with automatic `default_bg_rgb` reset on `set_html()`, and adds `HtmlView.css_rule_count() -> int`

### 0.54.0

- Upgraded **HTML Lite Control** (`HtmlView` in `src/runtime/gui/gui_html.c`, `lib/gui.myl`):
  - **Horizontal Scrollbar (`WS_HSCROLL`)**: Added `content_w` / `scroll_x` tracking, `SB_HORZ`, `WM_HSCROLL`, `Shift+MouseWheel`, `VK_LEFT`/`VK_RIGHT`, and `HtmlView.content_width() -> int` for wide `<pre>` blocks and fixed-width tables
  - **Table `rowspan` & Multi-Column `colspan`**: Full `rowspan` grid occupancy and proportional `colspan > 1` column width distribution
  - **Image Rendering (`<img>`)**: Added `<img src="..." width="..." height="..." alt="...">` rendering via Win32 GDI+ (`GdipLoadImageFromFile` + `GdipDrawImagePoints`) with aspect-ratio sizing and clean placeholder fallback

### 0.53.1

- Enhanced **HTML Lite Control** (`HtmlView` in `src/runtime/gui/gui_html.c`, `lib/gui.myl`):
  - **Nested Container Boxes**: `<div>`, `<section>`, `<article>`, and `<blockquote>` with `background-color`, `border*`, `padding*`, or `margin*` now wrap child headings, paragraphs, lists, and tables inside a single outer container box
  - **Mid-Word Token Wrapping**: Long unbroken tokens (e.g. URLs in narrow table cells) now wrap cleanly at UTF-8 character boundaries instead of overflowing
  - **Text Selection & Copy**: Added mouse drag text selection highlight, `Ctrl+C` UTF-16 Win32 clipboard copy, and `HtmlView.selected_text() -> str`

### 0.53.0

- Added **HTML Lite Control** (`HtmlView` in `lib/gui.myl`, `src/runtime/gui/gui_html.c`):
  - `Window.html_view(html, width, height, bg, stretch, stretch_h) -> HtmlView` with double-buffered GDI rendering, vertical scrolling (`WS_VSCROLL`, mouse wheel, arrow/page keys), DPI-aware fonts, and clickable `<a href="...">` links firing `Window.on_click(hv.widget(), ...)` with `hv.last_link()`
  - Supports headings (`<h1>`–`<h6>`), paragraphs/containers (`<p>`, `<div>`, `<section>`, `<article>`), `<blockquote>`, `<pre>`, `<code>`, `<mark>`, `<hr>`, `<br>`, `<ul>`/`<ol>`/`<li>`, inline formatting (`<b>`/`<strong>`, `<i>`/`<em>`, `<u>`, `<s>`/`<del>`, `<small>`, `<font>`), HTML entities, and `<table>`/`<tr>`/`<th>`/`<td>` (auto-sized & percentage/pixel column widths, `colspan`, `border`, `cellpadding`, cell text wrapping)
  - Inline CSS (`style="..."`): `color`, `background-color`/`background`, `font-size`, `font-weight`, `font-style`, `text-decoration`, `font-family`, `text-align`, `padding*`, `margin*`, `border*`, `width`
  - Methods: `set_html`, `html`, `last_link`, `scroll_to`, `content_height`, `block_count`, `table_count`, `link_count`, `widget`
- Wired an **HTML Lite** tab (`Ctrl+6`) into `examples/gui_explorer.myl` and added `tests/golden/html_demo.myl`

### 0.52.0

- Added **Canvas Image Drawing & PNG Export** via Win32 GDI+ (`src/runtime/gui/gui_canvas.c`, `lib/gui.myl`):
  - `Canvas.draw_image(path, x, y, w: 0.0, h: 0.0)` with lazy `gdiplus.dll` loading, `GpImage*` command caching, aspect-preserving auto-sizing when `w`/`h` are `0.0`, and full affine transform (`translate`/`scale`/`rotate`/pan/zoom) support via `GdipDrawImagePoints`
  - `Canvas.save_png(path) -> bool` exporting the rendered canvas to PNG via `GdipCreateBitmapFromHBITMAP` + `GdipSaveImageToFile`
- Added **`lib.plot`** (`lib/plot.myl`) 2D charting module on top of `gui.Canvas`:
  - `plot.chart(...)` builder with `add_line`, `add_scatter`, `add_bar`, `clear`, `free`, and `render(canvas, width, height)` featuring nice-number auto-scaled axes, grid lines, tick labels, rotated Y-axis label, and multi-series legend
  - Quick one-shot helpers `plot.line`, `plot.scatter`, and `plot.bar`
- Updated `examples/gui_explorer.myl` Canvas tab (`Ctrl+5`) with a **Plot** button and **Save PNG** export, and added `tests/golden/plot_demo.myl`

### 0.51.0

- Split `lib.gui` specialized widget methods out of `Widget` into thin typed handles (`lib/gui.myl`):
  - Added `Canvas`, `TreeView`, `DataGrid`, `Tabs`, `ScrollPane`, and `Splitter` structs returned by `Window.canvas`, `Window.treeview`, `Window.grid`, `Window.tabs`, `Window.begin_scroll`, and `Window.splitter`
  - Typed `Window.begin_tab(Tabs, ...)`, `Window.begin_pane(Splitter, ...)`, `Window.on_mouse_move(Canvas, ...)`, `Window.on_mouse_up(Canvas, ...)`, and `Window.on_view_change(Canvas, ...)` so mismatched widget calls (e.g. `button.draw_line(...)` or `button.add_column(...)`) fail at compile time
  - Added `.widget() -> Widget` on every typed handle for generic `Window.on_click` / `on_change` / `on_double_click` / `add_context_item` / `Tabs.attach` wiring, plus common visibility/enable/stretch/focus/tooltip methods directly on each handle
  - Updated `examples/gui_explorer.myl`, `tests/golden/gui_demo.myl`, and added `tests/fail/bad_gui_widget_type.myl`

### 0.50.0

- Added portable multithreading, synchronization, and channels in `lib.thread` (`lib/thread.myl`, `src/runtime/mylang_thread.c`):
  - **Threads**: `thread.spawn(fn() -> void) -> Thread` with full closure capture support, `Thread.join()`, `Thread.detach()`, `Thread.is_done()`, `thread.sleep_ms(ms)`, `thread.yield_now()`, `thread.current_id()`, and `thread.cpu_count()`
  - **Synchronization**: `Mutex` (`lock`, `try_lock`, `unlock`, `with_lock`, `free`), `AtomicInt` (`load`, `store`, `add`, `sub`, `swap`, `cas`, `free`), and `WaitGroup` (`add`, `done`, `wait`, `count`, `free`)
  - **MPMC Channels**: `thread.channel(capacity: 0)` supporting unbounded (golden-ratio ring growth) and bounded backpressure queues for strings (`send`, `try_send`, `recv`, `recv_timeout`, `try_recv`, `recv_result`, `try_recv_result`, `recv_timeout_result`) and 64-bit ints (`send_int`, `try_send_int`, `recv_int`, `recv_int_timeout`, `try_recv_int`, `recv_int_result`, `try_recv_int_result`), plus `len`, `has_msg`, `is_closed`, `close`, and `free`
- Made `src/runtime/mylang_mem.c` thread-safe: per-thread bump arena stacks (`_Thread_local` / `__declspec(thread)`) and atomic `live_allocs`/`live_bytes`/`total_allocs` counters, plus `-lpthread` linking on POSIX (`src/driver.cpp`)
- Added `Window.wake()` to `lib.gui` (`src/runtime/gui/gui_window.c`, `lib/gui.myl`) so worker threads can wake a sleeping Win32 GUI event loop via `PostMessageW(hwnd, WM_NULL, 0, 0)`
- Added `tests/golden/thread_demo.myl` covering concurrent threads, `Mutex`, `AtomicInt`, `WaitGroup`, unbounded/bounded channels, timeouts, and per-thread `lib.mem` arena isolation

### 0.49.1

- Fixed three `lib.gui` interaction and container-visibility bugs (`src/runtime/gui/`):
  - **Canvas keyboard arrow panning**: Handled `WM_GETDLGCODE` (returning `DLGC_WANTARROWS` when `interactive`) in `mylang_gui_canvas_wndproc` (`gui_canvas.c`) so `IsDialogMessageW` no longer intercepts arrow keys for dialog focus navigation
  - **Interactive Canvas mouse-wheel zoom**: Forwarded `WM_MOUSEWHEEL` directly to hovered interactive `GUI_W_CANVAS` controls in `mylang_gui_poll_event` (`gui_props.c`), preventing parent `ScrollPane` containers from hijacking wheel zoom and enabling hover-to-zoom without focus
  - **Recursive `ScrollPane` tab visibility**: Extended `gui_set_subtree_visible` (`gui_core.c`) to recurse into direct `GUI_W_SCROLL` children and propagated initial hidden state in `gui_add_widget` (`gui_widgets.c`), with regression coverage in `tests/golden/gui_demo.myl`

### 0.49.0

- Polished `lib.gui` 2D **Canvas** (`src/runtime/gui/gui_canvas.c`, `gui_core.c`, `lib/gui.myl`):
  - **Infinite world-space grid & origin axes**: Added `Widget.set_grid(spacing: 40.0, color: "#E5E7EB", axes: false)` with automatic 2x step coarsening when zoomed out so grid lines remain crisp at any pan/zoom level
  - **Live view-change events & keyboard navigation**: Added `Window.on_view_change(canvas, cb)` (`GUI_EVK_VIEW_CHANGE`, coalesced across wheel zoom, drag pan, and reset) plus keyboard shortcuts when focused and interactive (`+`/`-` center zoom, arrow keys pan, `0`/`Home` reset view)
  - **BMP image export**: Added `Widget.save_bmp(path) -> bool` to export the current rendered canvas to a 24-bit `.bmp` file via `GetDIBits`
- Upgraded `examples/gui_explorer.myl` Canvas tab (`Ctrl+5`) with the infinite world grid, live Zoom/Pan readout via `on_view_change`, and a **Save BMP** toolbar button, and expanded `tests/golden/gui_demo.myl`

### 0.48.0

- Added interactive **Mouse Pan & Zoom** (viewport translation and cursor-anchored scaling) to `lib.gui` 2D **Canvas** (`src/runtime/gui/gui_canvas.c`, `lib/gui.myl`):
  - `Window.canvas(..., interactive: bool = false)` and `Widget.set_interactive(enabled)` enabling mouse-wheel cursor-anchored zoom (`0.1x..20x`), right-drag / middle-drag / `Shift+Left-drag` panning (`IDC_SIZEALL` cursor + `SetCapture`), and middle double-click to reset view
  - Added `Widget.set_view(pan_x, pan_y, zoom)`, `Widget.reset_view()`, `Widget.pan_x()`, `Widget.pan_y()`, `Widget.zoom()`, `Widget.world_x()`, `Widget.world_y()`, and `Widget.simulate_wheel(x, y, delta)` for headless testing
- Polished `gui_canvas.c` rendering & performance:
  - Set `SetBkMode(hdc, TRANSPARENT)` at the start of `gui_canvas_render` for transparent dash/dot gaps over any background or fill
  - Guarded `scale_est`, `pen_w`, and point radius against `NaN`/`Inf` and clamped to `[1, 2000]`, skipped degenerate `draw_arc`, and emitted 4 corners directly for `draw_rounded_rect` when `radius <= 0`
  - Cached the 2x offscreen `HDC`/`HBITMAP` on `GuiCanvasState` across repaints (recreating only on resize and freeing in `gui_canvas_free`)
- Enabled interactive pan/zoom + world-space sketching and a **Reset View** button in `examples/gui_explorer.myl`, and expanded `tests/golden/gui_demo.myl`

### 0.47.0

- Upgraded and hardened `lib.gui` 2D **Canvas** (`src/runtime/gui/gui_canvas.c`, `gui_core.c`, `gui_window.c`, `gui_win32.c`, `lib/gui.myl`):
  - **Interactive mouse drag/hover events**: Added `Window.on_mouse_move(canvas, cb)`, `Window.on_mouse_up(canvas, cb)`, `Widget.mouse_down() -> bool`, and `Widget.simulate_mouse(x, y, kind)` with Win32 `SetCapture` / `ReleaseCapture`, coalesced `GUI_EVK_MOUSE_MOVE`, `GUI_EVK_MOUSE_UP`, and `WM_LBUTTONDBLCLK` -> `GUI_EVK_DBLCLICK`
  - **New primitives & stroke styles**: Added `Widget.draw_circle`, `Widget.draw_rounded_rect`, `Widget.draw_arc`, and `Widget.set_line_dash("solid" | "dash" | "dot" | "dashdot")` (geometric `ExtCreatePen` with round caps/joins, saved/restored via `save()`/`restore()`)
  - **Rendering quality & hardening**: Added 2x supersampled `HALFTONE` `StretchBlt` anti-aliasing (capped at 2048x2048), adaptive tessellation (`32..256` segments) for rotated/skewed ellipses, `GM_ADVANCED` `SetWorldTransform` text rendering (rotation, non-uniform scale, mirroring, and `\n` multiline), `CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS` + `WM_DPICHANGED` invalidation, finite/clamped `[-1e6, 1e6]` coordinate transforms, and fill-only ellipse +1px bounds fix
- Upgraded `examples/gui_explorer.myl` Canvas tab (`Ctrl+5`) with freehand click-and-drag sketching, rounded rect, circle, arc, dashed/dotted strokes, and multiline text, and expanded `tests/golden/gui_demo.myl`

### 0.46.0

- Added native 2D **Canvas** control (`GUI_W_CANVAS = 19`) to `lib.gui` (`src/runtime/gui/gui_canvas.c`, `lib/gui.myl`):
  - `Window.canvas(width, height, bg, x, y, stretch, stretch_h) -> Widget` with double-buffered Win32 `MylangCanvas` GDI rendering, DPI-aware scaling, and interactive click coordinates (`on_click`, `Widget.mouse_x()`, `Widget.mouse_y()`)
  - Drawing primitives with custom stroke/fill colors (`"#RRGGBB"` or presets) and widths/sizes: `draw_point`, `draw_line`, `draw_polyline`, `draw_rect`, `draw_ellipse`, `draw_polygon`, `draw_quad` (quadratic Bézier), `draw_bezier` (cubic Bézier), and `draw_text` (with `size`, `bold`, `italic`, rotated via `lfEscapement`), plus `clear(bg)` and `canvas_count()`
  - 2D affine coordinate transform stack (up to 32 levels): `save()`, `restore()`, `reset_transform()`, `translate(dx, dy)`, `scale(sx, sy)`, and `rotate(deg)`
- Added a 5th **Canvas** tab (`Ctrl+5`) to `examples/gui_explorer.myl` showcasing all primitives, curves, transforms, and click-to-plot interactivity, and expanded `tests/golden/gui_demo.myl` with headless canvas assertions

### 0.45.0

- Added native **Color Picker**, **Font Picker**, and **Date Picker** to `lib.gui` (`lib/gui.myl`, `src/runtime/gui/`):
  - `gui.pick_color(initial: "#0067C0") -> str` and `Window.pick_color(initial) -> str` (Win32 `ChooseColorW` with persistent custom color palette, returning `"#RRGGBB"` or `""` on cancel/headless)
  - `gui.pick_font(size: 10, bold: false, italic: false) -> FontChoice` and `Window.pick_font(...) -> FontChoice` (`struct FontChoice { family, size, bold, italic, ok }`, Win32 `ChooseFontW`)
  - `Window.date_picker(date: "", x, y, width, height, stretch) -> Widget` (`GUI_W_DATEPICKER = 18`, native Win32 `SysDateTimePick32` with `ICC_DATE_CLASSES`, ISO `"YYYY-MM-DD"` `text()`/`set_text()`, and `DTN_DATETIMECHANGE` -> `on_change`)
- Fixed two `lib.gui` edge cases:
  - Recursive tab visibility (`gui_set_subtree_visible` in `gui_core.c`) so switching tabs hides/shows children of nested `Splitter`, `GroupBox`, and inner `Tabs`
  - Added 5-attempt `Sleep(5)` retry loop (`gui_open_clipboard_retry` in `gui_dialogs.c`) around Win32 `OpenClipboard` to handle transient clipboard contention
- Wired Color, Font, and Date pickers into `examples/gui_explorer.myl` and added headless regression tests to `tests/golden/gui_demo.myl`

### 0.44.0

- Added `Widget.is_enabled() -> bool` getter to `lib.gui` (`lib/gui.myl`, `src/runtime/gui/gui_props.c`) to pair with `Widget.set_enabled(v)`
- Enabled full nested container support (`Tabs` and `Splitter`, in addition to `GroupBox`) inside `Window.begin_scroll` (`src/runtime/gui/gui_widgets.c`, `gui_window.c`, `gui_layout.c`, `gui_win32.c`): scroll-scoped container ownership matching, `MylangScrollPane` parenting and ancestor lookup for `MylangSplitterBar`, and 4-tier scroll layout (`direct -> splitter -> tabs -> groupbox`)
- Added headless assertions for `Widget.is_enabled()` and `Tabs` + `Splitter` inside `begin_scroll` to `tests/golden/gui_demo.myl`

### 0.43.0

- Modularized the 4,734-line `src/runtime/mylang_gui.c` monolith into 7 focused modules under `src/runtime/gui/` (`gui_core.c`, `gui_layout.c`, `gui_win32.c`, `gui_window.c`, `gui_widgets.c`, `gui_props.c`, `gui_dialogs.c`) included via the `src/runtime/mylang_gui.c` umbrella with zero C ABI or build-system changes
- Fixed Linux / non-Windows build of the GUI runtime: moved `gui_scroll_recompute_content` outside `#ifdef _WIN32` (in `gui_core.c`), gave `gui_layout.c` and `gui_win32.c` self-contained `#ifdef _WIN32` guards, and guarded Win32-only `gui_ev_push_coalesced` with `#ifdef _WIN32` for zero warnings under `-Wall -Wextra -Werror`

### 0.42.1

- Hardened `lib.gui` runtime and wrapper (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - Auto-closed `active_scroll_id` across `end_group`, `begin_tab`, `end_tab`, `begin_pane`, and `end_pane` (and auto-closed inner scroll-owned groups in `end_scroll`) so mismatched container calls cannot leak layout state
  - Enabled `GroupBox` nesting inside `begin_scroll` (`gui_alloc_widget` + unified `gui_layout_scroll_pass` helper for grouped stretch and flex rows)
  - Guarded `WM_COMMAND` menu dispatch against disabled menu items for defense-in-depth alongside `trigger_menu` and shortcut dispatch
  - Refreshed `WM_SETFONT` on both `tooltip_hwnd` and `custom_tooltip_hwnd` during `WM_DPICHANGED` so tooltips rescale across different-DPI monitors
  - Synced bound keyboard accelerators when `Window.set_menu_item_label(item_id, label, shortcut)` is given a non-empty `shortcut`

### 0.42.0

- Added native **Scrollable Container** (`GUI_W_SCROLL`) to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.begin_scroll(x, y, width, height, stretch, stretch_h) -> Widget` and `Window.end_scroll()`
  - `Widget.scroll_y() -> int`, `Widget.set_scroll_y(y, fire: false)`, and `Widget.scroll_content_height() -> int`
  - Uses a dedicated clipping Win32 `MylangScrollPane` viewport (`WS_CLIPCHILDREN | WS_VSCROLL | WS_BORDER`) with automatic scrollbar range/page sizing, `BeginDeferWindowPos` child scrolling, seamless `WM_COMMAND`/`WM_NOTIFY`/`WM_HSCROLL`/`WM_CONTEXTMENU` forwarding, and mouse-wheel scrolling over both empty space and non-scrollable child controls
- Added a 4th **Scroll** tab (`Ctrl+4`) to `examples/gui_explorer.myl` and headless scroll height/clamping assertions to `tests/golden/gui_demo.myl`

### 0.41.0

- Added **Menu & Context Menu Item State** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.set_menu_item_enabled(id, enabled)`, `Window.menu_item_enabled(id) -> bool`, `Window.set_menu_item_checked(id, checked)`, `Window.menu_item_checked(id) -> bool`, `Window.set_menu_item_label(id, label, shortcut: "")`, and `Window.menu_item_label(id) -> str` (works uniformly for both menu bar items and right-click context menu items)
  - Optional `enabled: bool = true` and `checked: bool = false` default parameters on `Window.add_menu_item` and `Window.add_context_item`
  - Syncs Win32 state via `EnableMenuItem`, `CheckMenuItem`, and `SetMenuItemInfoW` (`MIIM_STRING`, preserving flags), and automatically blocks bound keyboard shortcuts and `trigger_menu` while an item is disabled
- Fixed a Win32 ComCtl32 v6 crash when hovering custom-colored tooltips and clicking: separated native themed (`tooltip_hwnd`) and unthemed custom-colored (`custom_tooltip_hwnd`) tooltip controls so `SetWindowTheme` is set once at creation instead of re-entrantly inside `TTN_SHOW`
- Added a checkable `"Auto-Expand on Drop"` toggle to `examples/gui_explorer.myl` and disabled/checked/relabel assertions to `tests/golden/gui_demo.myl`

### 0.40.0

- Added native **Clipboard** support to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - Module-level `gui.clipboard_set(text) -> bool`, `gui.clipboard_get() -> str`, and `gui.clipboard_clear()` plus window-scoped `Window.clipboard_set(text)`, `Window.clipboard_get()`, and `Window.clipboard_clear()`
  - Uses native Win32 UTF-16 `CF_UNICODETEXT` (`OpenClipboard` / `EmptyClipboard` / `GlobalAlloc` / `SetClipboardData` / `GetClipboardData`) for visible windows and an isolated in-memory buffer in headless mode (`visible: false`) and on non-Windows so automated tests never clobber the user's clipboard
- Added Copy / Paste clipboard actions (`Ctrl+Shift+C`, `Ctrl+Shift+V`, and `TreeView` / `Grid` context menu items) to `examples/gui_explorer.myl` and headless clipboard assertions to `tests/golden/gui_demo.myl`

### 0.39.0

- Added native **File Drag-and-Drop** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`, `src/driver.cpp`):
  - `Window.on_drop_files(cb: fn([str]) -> void)`, `Window.dropped_files() -> [str]`, and `Window.simulate_drop_files(paths: [str])` (for headless tests)
  - Enables Win32 `DragAcceptFiles` when a drop handler is registered, handles `WM_DROPFILES` with dynamic UTF-16 `DragQueryFileW` buffers (supporting paths longer than `MAX_PATH`) + `DragFinish`, and links `-lshell32` on Windows
- Wired live file drag-and-drop import into `examples/gui_explorer.myl` (drops add files to both `TreeView` and `Grid`) and added headless drop coverage in `tests/golden/gui_demo.myl`

### 0.38.1

- Hardened `lib.gui` Win32 runtime (`src/runtime/mylang_gui.c`):
  - Cleared `win->tooltip_hwnd` and `win->tooltip_cbsize` in `WM_DESTROY` to prevent dangling handle access after window teardown
  - Cached the accepted `TOOLINFOW.cbSize` (`win->tooltip_cbsize`) so `TTM_ADDTOOLW`, `TTM_UPDATETIPTEXTW`, and `TTM_DELTOOLW` work reliably under both ComCtl32 v5 (`mylangc run`) and v6 (`mylangc build --gui`)
  - Enabled `SS_NOTIFY` automatically when attaching right-click context menus to `Label` widgets
  - Deduplicated Passes 2, 4, 6, and 8 in `gui_relayout_widgets` via `gui_layout_flex_row(...)`

### 0.38.0

- Added **per-widget Tooltip Colors** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Widget.set_tooltip(text, fg: "", bg: "")`, `Widget.set_tooltip_colors(fg: "", bg: "")`, `Widget.tooltip_fg() -> str`, and `Widget.tooltip_bg() -> str` supporting `"#RRGGBB"` and named presets (`"accent"`, `"danger"`, `"success"`, `"warning"`, `"muted"`, `"default"`)
  - Intercepts `TTN_SHOW` in `WM_NOTIFY` to toggle `SetWindowTheme(tooltip_hwnd, L"", L"")` + `TTM_SETTIPTEXTCOLOR` / `TTM_SETTIPBKCOLOR` per hovered widget (and restores the native Windows visual theme when no custom colors are set on a widget)
- Added per-widget custom tooltip colors to `examples/gui_explorer.myl` and headless color assertions to `tests/golden/gui_demo.myl`

### 0.37.0

- Added native **Hover Tooltips** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Widget.set_tooltip(text)` and `Widget.tooltip() -> str` (passing `""` removes the tooltip)
  - Lazily creates a native Win32 `TOOLTIPS_CLASSW` (`TTS_ALWAYSTIP | TTS_NOPREFIX`, `TTM_SETMAXTIPWIDTH = 320` for multiline wrapping) per window with `TTF_IDISHWND | TTF_SUBCLASS`, automatic `SS_NOTIFY` enablement for `Label` tooltips, and dynamic text updates via `TTM_UPDATETIPTEXTW`
- Added hover tooltips to `examples/gui_explorer.myl` and headless tooltip assertions to `tests/golden/gui_demo.myl`

### 0.36.0

- Added native **Right-Click Context Menus** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.add_context_item(widget, label, cb) -> int`, `Window.add_context_separator(widget)`, `Window.clear_context_menu(widget)`, and `Window.trigger_context_item(id)` (for headless tests)
  - Handles Win32 `WM_CONTEXTMENU` (both mouse right-click and keyboard `Shift+F10` / Apps key) with `TrackPopupMenu(..., TPM_RETURNCMD | TPM_NONOTIFY)`, automatic `TVM_HITTEST` right-click node selection on `TreeView`, selection sync on `Grid` and `ListBox`, and `DestroyMenu` cleanup on `Window.free()`
- Attached right-click context menus to both `TreeView` and `Grid` in `examples/gui_explorer.myl` and expanded `tests/golden/gui_demo.myl`

### 0.35.0

- Added **Keyboard Shortcuts / Accelerators** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.add_shortcut(combo, cb) -> int`, `Window.remove_shortcut(id)`, and `Window.trigger_shortcut(combo)` (for headless tests)
  - Optional `shortcut: str = ""` parameter on `Window.add_menu_item(...)` that right-aligns the shortcut hint (`label\tshortcut`) in the Win32 menu and binds the accelerator automatically to the menu item's handler
  - Case-insensitive parser supporting `Ctrl` / `Shift` / `Alt` + `A`–`Z`, `0`–`9`, `F1`–`F12`, `Enter`, `Esc`, `Tab`, `Space`, `Backspace`, `Delete`, `Insert`, `Home`, `End`, `PageUp`/`PageDown`, arrow keys, and `Plus`/`Minus`
  - Focus-aware Win32 interception (`WM_KEYDOWN` / `WM_SYSKEYDOWN`): bare editing keys aren't hijacked while typing inside `input` or `textarea` controls, while `Ctrl`/`Alt` combos, `F1`–`F12`, and `Esc` fire globally
- Wired shortcuts (`Ctrl+1/2/3`, `Ctrl+R`, `Ctrl+E`, `Ctrl+Shift+E`, `F5`, `F6`, `Ctrl+Q`) into `examples/gui_explorer.myl` and added headless coverage in `tests/golden/gui_demo.myl`

### 0.34.0

- Added DPI-aware **Label & Widget Typography** to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.label(...)` now accepts optional `size: int = 0` (pt), `bold: bool = false`, `italic: bool = false`, and `color: str = ""` (`"#RRGGBB"` or presets `"muted"`, `"accent"`, `"success"`, `"warning"`, `"danger"`, `"default"`)
  - Added `Widget.set_font(size, bold, italic)`, `Widget.set_color(color)`, `Widget.font_size()`, and `Widget.color()`
  - Custom per-widget `HFONT` handles scale automatically on `WM_DPICHANGED` and are cleaned up on `Window.free()`, while `WM_CTLCOLORSTATIC` / `WM_CTLCOLORBTN` applies custom text colors seamlessly over both top-level and tab-owned backgrounds
- Styled headings and metadata in `examples/gui_explorer.myl` and added typography assertions in `tests/golden/gui_demo.myl`

### 0.33.1

- Eliminated `TabControl` header flicker during splitter drags and live window resizing (`src/runtime/mylang_gui.c`):
  - Added `WS_CLIPCHILDREN` to `MylangGuiWindowClass` (and `WS_EX_TRANSPARENT` to `GroupBox` so group interiors still paint cleanly) so parent `WM_ERASEBKGND` never wipes child controls during reflow
  - Subclassed `WC_TABCONTROLW` with off-screen double-buffered `WM_PAINT` (`WM_PRINTCLIENT` + `BitBlt`) and no-op `WM_ERASEBKGND` to eliminate `SysTabControl32`'s `CS_HREDRAW | CS_VREDRAW` header flashing

### 0.33.0

- Added native draggable **Splitter** container to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.splitter(vertical, pos, min_first, min_second, ...)` + `Window.begin_pane(split, 0|1)` / `Window.end_pane()` supporting both vertical (`left | right`, `IDC_SIZEWE`) and horizontal (`top / bottom`, `IDC_SIZENS`) split panes
  - Custom `MylangSplitterBar` Win32 divider control with subtle hover/drag highlight, centered 3-dot grip, `SetCapture` live dragging with `BeginDeferWindowPos` atomic reflow, `min_first`/`min_second` clamping, `value()`/`set_value(pos, fire)` programmatic control, and coalesced `on_change` notifications
  - Extended `gui_relayout_widgets` to 8 ordered passes so split panes seamlessly host multi-widget layouts, flex rows, `TabControl`s, and nested `GroupBox`es
- Upgraded `examples/gui_explorer.myl` to place its `TreeView` and `TabControl` inside a live draggable vertical splitter and expanded `tests/golden/gui_demo.myl`

### 0.32.0

- Polished `lib.gui` layout, repainting, and container ergonomics (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - **Ergonomic `GroupBox` nesting**: Added `Window.begin_group(title, ...)` / `Window.end_group()` with automatic inner padding (`12px` horizontal, `22px` caption clearance), auto-sizing height on `end_group()` when `height <= 0`, `WS_CLIPSIBLINGS` + `HWND_TOP` Z-order for grouped children, and 6-pass `gui_relayout_widgets` support so stretching widgets and flex rows inside a `GroupBox` (top-level or inside a `TabControl`) stay aligned to the group's inner bounds
  - **Atomic resize batching**: `gui_relayout_widgets` now batches child `HWND` moves via `BeginDeferWindowPos` / `DeferWindowPos` / `EndDeferWindowPos` (with `MoveWindow` fallback), eliminating live-resize flicker
  - **Tab-owned button background**: `WM_CTLCOLORBTN` now returns `COLOR_WINDOW` for tab-owned buttons so pushbuttons blend cleanly onto the white Common Controls v6 tab surface
- Upgraded `examples/gui_explorer.myl` Inspector tab to group controls with `begin_group` / `end_group` and updated `tests/golden/gui_demo.myl`

### 0.31.1

- Fixed 3 Win32/layout bugs in `lib.gui` (`src/runtime/mylang_gui.c`):
  - Tab-owned children now receive `WS_CLIPSIBLINGS` and `HWND_TOP` Z-order (at creation and in `tab_attach`), and `WM_CTLCOLORSTATIC` returns `COLOR_WINDOW` for tab-owned static/checkbox/radio/groupbox controls so they blend cleanly with the white Common Controls v6 tab surface
  - `gui_relayout_widgets` now resolves top-level widgets and top-level flex rows before laying out tab-owned children and tab-owned flex rows, so a `TabControl` inside a flex row propagates its final stretched width and horizontal offset to its page children
  - `gui_alloc_widget` now captures `in_auto_row` before mutating `x`/`y` so explicit-coordinate widgets created inside `begin_row` are not absorbed into flex-row layout
- Upgraded `examples/gui_explorer.myl` to showcase `TabControl` (Files Grid, Inspector with `GroupBox`, and Notes) paired with `TreeView` in a live flex-row split layout

### 0.31.0

- Upgraded `lib.gui` layout & containers (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - **Flex Row Layout**: `begin_row` / `end_row` now tracks row membership (`row_id`) and distributes remaining horizontal space evenly across any `stretch: true` widgets in the row while keeping sibling fixed-width controls pinned cleanly without overlap
  - **Native `TabControl`** (`WC_TABCONTROLW` + `ICC_TAB_CLASSES`): `Window.tabs(items, selected, ...)`, `Window.begin_tab(tabs, page)` / `Window.end_tab()`, `Widget.attach(page, child)`, `Widget.add_tab(title)`, `TCN_SELCHANGE` notifications, automatic page visibility toggling, and inner-margin relayout for stretching tab children
  - **Native `GroupBox`** (`BS_GROUPBOX` with `WS_CLIPSIBLINGS`): `Window.groupbox(title, ...)`
  - Added `Widget.is_visible()`, `Widget.node_child_count(node_id)` for TreeView, and `Widget.set_column_title(col, title)` for Grid
  - Enabled flex-stretching toolbar inputs in `examples/gui_showcase.myl` and `examples/gui_explorer.myl`, and expanded `tests/golden/gui_demo.myl`

### 0.30.1

- Hardened & polished `lib.gui` (`src/runtime/mylang_gui.c`):
  - `Window.set_min_size` now immediately resizes an existing Win32 window when its current client size is below the new minimum
  - `TreeView.remove_node` explicitly clears Win32 caret selection when removing a subtree containing the selected node so Win32 and in-memory selection never drift
  - `Grid` sorting is now numeric-aware (`strtod` full-match) with case-insensitive ASCII fallback, and renders native Windows sort arrows (`HDF_SORTUP` / `HDF_SORTDOWN`) on the active header column
  - Applied dynamic `uxtheme.dll` `"Explorer"` theme to `SysTreeView32` and `SysListView32` (zero extra link dependencies)
  - Added `Ctrl+A` select-all handling for `input` and `textarea` controls in `mylang_gui_poll_event`

### 0.30.0

- Added native **TreeView** (`SysTreeView32`) and **Grid** (`SysListView32` report mode with full-row selection, gridlines, double buffering, and clickable column-header sorting) controls to `lib.gui` (`src/runtime/mylang_gui.c`, `lib/gui.myl`):
  - `Window.treeview(...)` with `add_node`, `remove_node`, `node_text`, `set_node_text`, `node_parent`, `expand`, `is_expanded`, `selected`, `set_selected`, `selected_text`, `item_count`, `clear_items`, `on_change`, and `on_double_click`
  - `Window.grid(columns, col_widths)` with `add_column`, `column_count`, `set_column_width`, `add_row`, `remove_row`, `row_count`, `cell`, `set_cell`, `sort_by`, `selected`, `set_selected`, `selected_text`, `item_count`, `clear_items`, `on_change`, `on_double_click`, and DPI-aware column width rescaling
- Added master-detail demo `examples/gui_explorer.myl` (`build_gui_explorer` CTest) and expanded `tests/golden/gui_demo.myl` for full headless TreeView & Grid verification

### 0.29.1

- Fixed `lib.gui` edge cases (`src/runtime/mylang_gui.c`, `lib/gui.myl`): `Window.close()` now destroys the Win32 HWND synchronously instead of lingering until `Window.free()`, `Window.add_menu` re-adjusts the initial window outer height with `bMenu = TRUE` so the menu bar never clips client widgets, radio groups now automatically set `WS_GROUP` on the first radio and on the following non-radio control, `gui_relayout_widgets` preserves original widget dimensions when toggling `set_stretch`/`set_stretch_h`, and added `Window.set_min_size(width, height)` (`WM_GETMINMAXINFO`)
- Fixed `src/codegen.cpp` (`emit_lambda`): isolated `val_types_` and `array_elem_ty_` per closure body to prevent SSA register (`%tN`) type collisions between outer functions and nested closures
- Added comprehensive native desktop showcase `examples/gui_showcase.myl` ("mylang Workbench") exercising all `lib.gui` controls, menus, status bar, timers, file dialogs, `stretch`/`stretch_h`, `on_resize`, and `on_close` (`build_gui_showcase` CTest)

### 0.29.0

- Expanded `lib.gui` (`lib/gui.myl`, `src/runtime/mylang_gui.c`) and `mylangc build --gui` (`src/driver.cpp`, `src/main.cpp`): added native menu bar (`add_menu`, `add_menu_item`, `add_menu_separator`, `trigger_menu`), status bar (`set_status`, `status`), interval timers (`set_interval`, `clear_interval`, `tick` via `WM_TIMER`), mutually-exclusive radio buttons (`radio` with `group: bool`), vertical stretch (`stretch_h: bool` / `set_stretch_h` respecting status bar height), dedicated event channels (`on_submit` for Enter in `input`, `on_double_click` for `listbox`, `on_resize` + `width()`/`height()`/`set_size()`), `--gui` flag on `mylangc build` to link Windows GUI executables without a console window (`/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup`), and self-contained binary `.res` (`RT_MANIFEST`) emission plus automatic `llvm-mingw` (`windows-gnu`/UCRT) target detection via `MYLANG_CLANG` so Windows builds work cleanly on both MSVC `clang` and `llvm-mingw` without requiring `mt.exe` on `PATH`

### 0.28.1

- Hardened & polished `lib.gui` (`lib/gui.myl`, `src/runtime/mylang_gui.c`): switched all Win32 APIs to UTF-16 (`*W`) with UTF-8 conversion for full Unicode support, added PerMonitorV2 DPI scaling (`GetDpiForWindow`, `AdjustWindowRectExForDpi`, `SystemParametersInfoForDpi`, `WM_DPICHANGED` live rescaling, and true client-area sizing), eliminated returned-string use-after-free (`get_text`, `selected_text`, `title` now return owned copies), made programmatic setters (`set_text`, `set_value`, `set_checked`, `set_selected`) suppress events by default with opt-in `fire: bool = false` (preventing `on_change` feedback loops), fixed multi-window `PostQuitMessage` lifecycle, deferred `ShowWindow` to `win.run()` / `win.show()` to eliminate startup flicker, added `stretch: bool` `WM_SIZE` reflow, `Window.on_close` interception, and owned modal dialogs (`win.alert`, `win.confirm`, `win.open_file`, `win.save_file`)

### 0.28.0

- Reorganized project layout: top-level `lib/` standard library (resolved globally by `mylangc` via `MYLANG_LIB_DIR` env var, built-in `MYLANG_LIB_DIR`, or `<exe_dir>/../lib` for `import lib.*` / `import std.*` from any directory), curated user demos in `examples/`, positive test sources alongside `.out` files in `tests/golden/`, and negative compile-fail tests in `tests/fail/`

### 0.27.0

- Polished `lib.gui` (`examples/lib/gui.myl`, `src/runtime/mylang_gui.c`, `src/driver.cpp`): automatic Windows Common Controls v6 (`6.0.0.0`) + `PerMonitorV2` DPI-aware manifest embedding whenever `lib.gui` is used, native Segoe UI system UI font (`SPI_GETNONCLIENTMETRICS`), `InitCommonControlsEx`, `IsDialogMessageA` Tab navigation, horizontal row layout (`.begin_row`, `.end_row`, `.set_padding`), `resizable` window option, `input` placeholder (`EM_SETCUEBANNER`), `textarea`, `select` dropdown, `listbox`, `slider`, `progress`, `separator`, `.set_visible`, `.focus`, and native dialogs (`gui.confirm`, `gui.open_file`, `gui.save_file`)

### 0.26.0

- Portable native GUI module `lib.gui` (`examples/lib/gui.myl`, `src/runtime/mylang_gui.c`, auto-linking `-luser32 -lgdi32` on Windows): `gui.window`, `gui.alert`, `Window` (`.label`, `.button`, `.input`, `.checkbox`, `.on_click`, `.on_change`, `.set_title`, `.title`, `.widget_count`, `.run`, `.close`, `.free`), and `Widget` (`.text`, `.set_text`, `.checked`, `.set_checked`, `.set_enabled`, `.click`), with named arguments, default parameters, vertical auto-layout, native Win32 controls on Windows, and headless event-loop mode for deterministic testing/Linux (`examples/gui_demo.myl`, `examples/gui_counter.myl`)

### 0.25.0

- Default parameter values (`def f(x: int, step = 1)`) and struct field defaults (`struct WindowOpts` with `width: int = 800`), working with positional omission, selective named-argument overrides, type inference from defaults, methods, generics, and cross-module constants (`examples/default_params_demo.myl`, `examples/bad_default_order.myl`)

### 0.24.0

- Named arguments (`name: expr`) for functions, methods (`self` bound automatically), struct constructors, generic functions/structs, and first-class lambdas, with positional-before-named mixing, compile-time unknown/duplicate/missing parameter checks, and multiline call argument lists (`examples/named_args_demo.myl`, `examples/bad_named_arg.myl`)

### 0.23.0

- RFC 4180 CSV/TSV parser and serializer `lib.csv` (`examples/lib/csv.myl`, `src/runtime/mylang_csv.c`): `parse`, `parse_with`, `parse_tsv`, `parse_file`, `parse_file_with`, `new_doc`, `new_doc_with`, `CsvResult` (`Ok`/`Err`), and `CsvDoc` (`.rows`, `.cols`, `.get`, `.row`, `.headers`, `.row_map`, `.add_row`, `.stringify`, `.free`)
- Compiler fix (`src/codegen.cpp`): clear per-function `val_types_` and `array_elem_ty_` tables in `emit_function` to prevent cross-function SSA register name collisions

### 0.22.0

- Closure-driven unit test runner `lib.test` (`examples/lib/test.myl`, `src/runtime/mylang_test.c`): `Suite` (`suite`, `.it`, `.skip`, `.passed`, `.failed`, `.finish`), `T` assertion context (`.ok`, `.fail`, `.eq_int`, `.ne_int`, `.eq_i64`, `.eq_bool`, `.eq_str`, `.ne_str`, `.near`, `.contains`)

### 0.21.0

- Portable `lib.crypto` module (`examples/lib/crypto.myl`, `src/runtime/mylang_crypto.c`): FIPS 180-4 `sha256` & streaming `sha256_file`, RFC 2104 `hmac_sha256`, IEEE `crc32`, `fnv1a64`, `constant_time_eq`, `hex_encode`/`hex_decode`, RFC 4648 `base64_encode`/`base64_decode` & `base64url_encode`/`base64url_decode`, OS CSPRNG (`random_hex`, `random_token`, `random_u64`), and RFC 4122 `uuid_v4`

### 0.20.0

- Structured leveled `lib.log` module (`examples/lib/log.myl`): `Level` (`Debug`/`Info`/`Warn`/`Error`/`Off`), `Format` (`Text`/`Json`), fluent `Logger` builder (`new_logger`, `named`, `.level`, `.format`, `.with_timestamp`, `.to_stdout`, `.to_stderr`, `.to_file`), ISO-8601 UTC timestamps, structured `{str: str}` key-value fields (`debug_kv`, `info_kv`, `warn_kv`, `error_kv`), `parse_level`, and top-level logging helpers

### 0.19.0

- Linear-time PikeVM `lib.regex` module (`examples/lib/regex.myl`, `src/runtime/mylang_regex.c`): `compile` -> `CompileResult`, `Regex` (`.is_match`, `.full_match`, `.find`, `.find_from`, `.find_all`, `.replace`, `.replace_all`, `.split`, `.free`), `Match` capture groups (`.start`, `.end_pos`, `.text`, `.group`, `.has_group`, `.group_count`, `.free`), one-shot helpers, character classes (`\d`/`\w`/`\s`/`[...]`), anchors (`^`, `$`, `\b`, `\B`), alternation, `(?:...)`, greedy/lazy quantifiers (`*`, `+`, `?`, `{m,n}`), and `$0`–`$15`/`$$` replacement backreferences

### 0.18.0

- Native `u8` type, packed `[u8]` byte arrays, `u8(x)` / `bytes_from_ptr`, and qualified module internal resolution
- Tagged-union `enum` + exhaustive `match` (unit enums as `i32`, payload enums as `{ i32, [N x i64] }`, primitive `match`)
- Slicing (`xs[lo..hi]`), functional `splice`, in-place `push`/`pop`/`splice_mut` with golden-ratio (~1.618×) growth, negative indexing, `[T] + [T]`, `len(str)`, `str[i] -> u8`, `str_bytes`/`bytes_to_str`
- Dictionary types `{K: V}` (`MylangMap*` with golden-ratio rehash, `m[k]`/`m[k] = v`, `len`, `has`, `get`, `del`, `keys`, `values`, `for k in m`)
- C-backed `lib.json` module (RFC 8259 parser, DOM, compact/pretty serializer, `JsonKind` / `JsonResult`)
- Top-level `const` declarations (flat and qualified imports), hex (`0x`) / binary (`0b`) / `_` numeric literals, `\r`/`\0` string escapes, bitwise operators (`&`, `|`, `^`, `~`, `<<`, `>>`, `&=`, `|=`, `^=`, `<<=`, `>>=`), lexical `defer` snapshots inside `match` arms, and unique per-process temp paths for parallel `ctest -j`
- Native signed `i64` type, `i64(x)` / `float(x)` / `int(float)` / `str(x)` conversions, `f"..."` string interpolation, and portable `lib.os` (`args`, `env`, `env_or`, `cwd`, `exit`, `clock_ms`, `platform`, `read_line`) and `lib.str` (`trim`, `starts_with`, `ends_with`, `contains`, `find`, `replace`, `split`, `join`, `to_upper`, `to_lower`, `parse_i64`, `parse_float`) modules
- Methods on structs and enums (`def Type.method(self, ...)` with chained calls), builtin method syntax on arrays/dicts/strings (`xs.push`, `xs.pop`, `xs.len`, `xs.cap`, `m.has`, `m.get`, `m.del`, `m.keys`, `m.values`, `m.len`, `s.len`), `in` / `not in` membership operator on dicts and strings, and postfix `?` error propagation across matching or distinct Result-like enums (`Ok`/`Err`, running `defer` on early `Err` return)
- Deterministic memory management (`src/runtime/mylang_mem.c`, `lib.mem`): unified tracked allocator (`mylang_alloc`/`mylang_calloc`/`mylang_realloc`/`mylang_free`), explicit `.free()` on arrays `[T]` and dicts `{K: V}`, nested scoped bump arenas (`mem.arena_push`, `mem.arena_pop`, `mem.arena_reset`, `mem.persist_str`) with golden-ratio block growth, and runtime allocation stats (`mem.live_allocs`, `mem.live_bytes`, `mem.total_allocs`, `mem.arena_used`, `mem.arena_depth`)
- Parametric generics via AST-level monomorphization (`src/monomorph.hpp`/`src/monomorph.cpp`): generic `struct Box[T]`, `enum Option[T]` / `enum Result[T, E]`, `def f[T](...)`, and generic methods `def Box[T].get(self) -> T`, including qualified module generics (`import lib.result`), nested generic types (`Box[result.Option[int]]`), generic `match` patterns, `sizeof(Box[int])`, and `?` propagation across distinct `Result[T, E]` instantiations; standard `lib.result` module (`examples/lib/result.myl`)
- First-class functions & closures: `fn(T1, T2) -> R` function types, single-expression (`fn(x) => expr`) and multi-statement (`fn(x: int) -> int ... end`) lambdas with bidirectional parameter type inference, nested `def` closures, first-class top-level and qualified module functions (with zero-allocation thunks), heap-backed mutable capture environments (`%Closure = { code_ptr, env_ptr }` allocated via `mylang_alloc`), indirect calls on variables/arrays/dicts/struct fields/returned closures, and generic higher-order `lib.iter` (`map`, `filter`, `reduce`, `any`, `all`)
- Portable `lib.path` module (`examples/lib/path.myl`, backed by `mylang_stdlib.c`): lexical path operations (`clean`, `join`, `join_all`, `dirname`, `basename`, `ext`, `stem`, `has_ext`, `with_ext`, `split`, `relative`, `is_abs`, `to_posix`, `to_native`, `sep`, `abs`) and cross-platform filesystem/directory operations (`exists`, `is_file`, `is_dir`, `mkdir`, `mkdir_all`, `rmdir`, sorted `list_dir`, and closure-driven recursive `walk`)
- Pure-mylang `lib.args` CLI parser module (`examples/lib/args.myl`): fluent `Parser` builder (`new_parser`, `.flag`, `.option`, `.parse`, `.parse_os`, `.usage`), combined short flags (`-vf`), `--opt=val` / `-o=val`, `--no-flag` negation, `--` end-of-options separator, automatic `-h`/`--help` handling, and typed `Parsed` getters (`.flag`, `.is_set`, `.get`, `.get_or`, `.get_int`, `.get_i64`, `.get_float`, `.pos`, `.pos_count`)
- Hardened `lib.os` (`examples/lib/os.myl`) and new `lib.sys` (`examples/lib/sys.myl`) backed by `mylang_stdlib.c`: `os.has_env`/`set_env`/`unset_env`, `os.chdir`, `os.pid`, `os.sleep_ms`, `os.time_ms`, `os.cpu_count`, `os.temp_dir`, `os.home_dir`, `os.exec`, `os.exec_capture` (`ExecResult`); `sys.os`, `sys.arch`, `sys.pointer_size`, `sys.endian`, `sys.is_windows`/`is_linux`/`is_macos`, `sys.executable`, `sys.write`/`writeln`/`ewrite`/`eprint`/`flush`, `sys.is_tty_stdout`/`is_tty_stdin`, `sys.read_all_stdin`, `sys.panic`, and `sys.version`
- C-backed `lib.toml` module (`examples/lib/toml.myl`, `src/runtime/mylang_toml.c`): TOML v1.0 parser (comments, bare/quoted/dotted keys, `[table]` & `[[array_of_tables]]`, inline tables, basic/multiline/literal strings with `\u`/`\U` escapes, decimal/hex/octal/binary/`_` integers, floats, booleans, multiline arrays), `parse`/`parse_file`/`stringify` serializer, dotted-path typed getters (`get_path`, `has_path`, `get_str`, `get_int`, `get_i64`, `get_float`, `get_bool`), and programmatic DOM builders (`table`, `array`, `set`, `push`, `bool_val`, `int_val`, `i64_val`, `float_val`, `str_val`)
- Portable `lib.time` module (`examples/lib/time.myl`, `src/runtime/mylang_time.c`): wall & monotonic clocks (`now_ms`, `now_ns`, `monotonic_ms`, `monotonic_ns`, `sleep_ms`), `Duration` & `Instant` stopwatch types, 64-bit proleptic Gregorian `DateTime` (`utc_now`, `local_now`, `from_unix_ms`, `local_from_unix_ms`, `make`, `make_tz`, `to_unix_ms`, `to_utc`, `to_offset`, `add_ms`, `add_seconds`, `add_days`, `diff_ms`, `is_leap_year`, `days_in_month`, `weekday_name`, `month_name`), and ISO-8601 formatting/parsing (`format_iso`, `format_date`, `format_time`, `parse_iso` -> `TimeResult`)
- Portable `lib.http` module (`lib/http.myl`, `src/runtime/mylang_http.c`, Win32 `-lws2_32` + dynamic `winhttp.dll` HTTPS/TLS 1.2/1.3 & gzip decompression + POSIX sockets): URL parser (`parse_url`, IPv6 support), RFC 3986 `url_encode`/`url_decode`, `build_query`/`parse_query`, HTTP/1.1 + HTTPS client (`get`, `head`, `post`, `put`, `patch`, `del`, `post_json`, `put_json`, `patch_json`, `download`, reusable value-type `Request` builder with `.header`/`.add_header`/`.json`/`.bearer_auth`/`.basic_auth`/`.query`/`.body_str`/`.timeout`/`.follow_redirects`/`.no_redirects`/`.send`/`.send_async`, automatic `301`/`302`/`303`/`307`/`308` redirect following with relative `Location` resolution, $O(N)$ incremental chunked decoding, binary-safe `body_len`/`save_body`, multi-value `header_all`, `headers()`, `content_type()`, `is_redirect()`, `url()`), and IPv4/IPv6 HTTP/1.1 `Server` (`listen`, `.port`, `.accept`, `IncomingRequest` with `query_params`, `headers`, `header_all`, `body_len`, chunked request body decoding, `reply`, `reply_with_headers`, `reply_raw_headers`, `reply_json`, `reply_html`, `reply_text`, `reply_redirect`, `reply_file`)
- Portable `lib.process` module (`examples/lib/process.myl`, `src/runtime/mylang_process.c`): argv-safe child process spawning (`CreateProcessA` on Windows with quoting + env block, `fork`/`execvp` on POSIX), `Command` fluent builder (`cmd`, `.arg`, `.args`, `.cwd`, `.env`, `.stdin_str`, `.output`, `.spawn`), deadlock-free `stdout`/`stderr` capture (`Output`), interactive `Child` (`pid`, `write_stdin`, `close_stdin`, `read_stdout`, `read_stderr`, `poll`, `wait`, `kill`, `free`), and `run`/`run_shell`

### 0.17.0

- Allow `usize` as `extern def` return type (e.g. `strspn`, `fread`, `fwrite`)
- FFI pointer and memory builtins: `null()`, `ptr_to_str`/`str_to_ptr`, `load_f64`/`store_f64`, `load_usize`/`store_usize`, `array_ptr(a)`, and `sizeof(T)` (with exact C-ABI struct alignment tracking)
- Stack/lvalue pointer builtin `addr_of(x)` for local variables, nested struct fields, and array elements (enabling C out-params and struct `memcpy`), with entry-block parameter promotion dominance fix
- C callback function pointers via `fn_ptr(f) -> ptr` (`examples/ffi_qsort_cb.myl`) and variadic `extern def` with trailing `...` (`examples/ffi_variadic.myl`, with `-llegacy_stdio_definitions` on Windows)
- Typed dynamic function-pointer calls via `extern dyn def` (`examples/ffi_dyn_typed.myl`) and function-scoped LIFO `defer <stmt>` cleanup (`examples/ffi_defer.myl`)
- Golden tests `ffi_ergonomics`, `ffi_addr_of`, `ffi_qsort_cb`, `ffi_variadic`, `ffi_defer`, and `ffi_dyn_typed`, plus 6 caret compile-fail tests

### 0.16.0

- Table-driven `raw_call*` registry (`src/ffi_builtins.hpp`) shared across typechecker, codegen, and reserved-symbol checks
- Source-line/caret propagation through `unify()` and `resolve_ann()` for type, struct, arity, and unknown-type errors
- Pointer memory builtins: `ptr_add`, `load_u8`/`store_u8`, `load_i32`/`store_i32`, `load_ptr`/`store_ptr`
- Generalized struct field assignment (`p.inner.x = v`, `ps[i].x = v`) via GEP lvalue lowering (`examples/struct_lvalue.myl`)
- First-class `usize` arithmetic (`+`, `-`, `*`, `/`, `%`), unsigned comparisons, `let x: usize = …` widening, and `print(u)` (`examples/usize_ops.myl`)
- Cross-file diagnostic source tracking so type errors in imported `.myl` modules display the imported file's path, line, and caret (`compile_fail_import_err_caret`)
- Golden tests `ffi_mem_rw.myl` (heap read/write + dynamic `memcpy`) and `ffi_bool_ret.myl` (non-`1` C `BOOL` coercion), plus caret compile-fail tests for type mismatch, `malloc` signature validation, and empty `as ""` symbols

### 0.15.0

- Pointer/handle casts: `ptr_to_int`, `int_to_ptr`, `ptr_to_usize`, `usize_to_ptr`
- Mixed `raw_call*`: `raw_call2pi` / `2ip` / `2ss` / `2sp` / `2ff`, `raw_call3ppi` (`memcpy`), `raw_call3ipi`
- Examples `ffi_ptr_cast.myl`, `ffi_strcmp_dyn.myl`

### 0.14.0

- `extern def name as "symbol"` for link-time FFI aliases; `usize` type for C `size_t` (`extern` parameters)
- `raw_call0p` / `raw_call1p` / `raw_call1pp` / `raw_call1v` / `raw_call2pp` for pointer-heavy dynamic FFI
- Link-time `extern` `bool` results coerced from native `i32`; `examples/ffi_heap.myl`, `examples/ffi_malloc_dyn.myl`
- `examples/lib/c_rt.myl` adds `malloc` / `free` / `memcpy` stubs

### 0.13.0

- Typechecker reports source lines for calls, `extern def` validation, struct/name conflicts, and most statement errors (caret on `check` failures)
- Golden `examples/struct_array.myl` (array of struct values; `ps[i].field`)
- Test `compile_fail_reserved_extern_caret` ensures compile-fail diagnostics include a caret

### 0.12.0

- Typechecker and parser errors use `diag::fail` with source caret (lexer + most inference errors)
- `examples/ffi_libm.myl` (`extern sin`); Unix links `-lm` automatically; `examples/lib/user32.myl` stub pack
- Compile-fail test for reserved `extern` symbols (`examples/bad_extern_reserved.myl`)
- LLVM float literals always emit `double` form (e.g. `0.0`); `extern` float args coerce from `int`

### 0.11.0

- Fix array element allocation size for `ptr`, `str`, and struct elements (64-bit-safe)
- `is_null(ptr)`; `raw_call1f`; null-pointer abort in `raw_call*`; `dlsym` no longer masks failures on a valid handle
- `extern def` → `void` returns; Win32 `bool` FFI lowered as `i32`; reserved symbol conflicts rejected
- Linux CI job; portable golden runner script; `build_ffi_puts` link test; `array_ptr` / `ffi_dlsym_miss` goldens
- Deduped `link` lines; quoted `MYLANG_LDFLAGS`; deterministic `ffi_kernel32` via `SetLastError(42)`

### 0.10.0

- More `raw_call*` helpers (`raw_call3`, `raw_call4`, `raw_call4isss`, `raw_call0v`)
- Examples: `ffi_kernel32.myl`, qualified stubs `lib/c_rt.myl`, `win32_messagebox.myl`

### 0.9.0

- `ptr` type; runtime `dlopen` / `dlsym` / `dlclose` and `raw_call*` indirect cdecl helpers
- `src/runtime/mylang_rt.c` linked into every executable
- Example `examples/ffi_dynamic.myl` + golden test

### 0.8.0

- Link-time FFI: top-level `link "…"` and `extern def … end` (C ABI, scalar + `str` types)
- `MYLANG_LDFLAGS` for extra linker arguments
- Example `examples/ffi_puts.myl` + golden test

### 0.7.0

- Diagnostics: `file:line:col` messages with caret snippets for parse/driver failures
- Qualified imports: `import lib.math` → call `math.square(…)`; dotted type names in annotations
- `str(float)`; `print` accepts int, float, bool, and str
- LLVM IR syntax-checked with `clang -x ir` before linking
- `examples/import_demo.myl` uses `import lib.math`

### 0.6.0

- Top-level `import` (bare name or quoted path), transitive file merge
- `mylangc check` for parse + typecheck without linking
- GitHub Actions CI (build + CTest on Windows)
- Example `examples/import_demo.myl` + `examples/lib/math.myl`

### 0.5.0

- Optional type annotations: `let x: int`, `def f(x: int) -> int`, struct field `x: int`
- Builtin `str` / `int` conversions
- Example `examples/annotations.myl` + golden test

### 0.4.0

- `struct` / `end` records with inferred field types
- Construction `Name(…)`, field get `p.x`, field assign `p.x = …`
- Example `examples/structs.myl` + golden test

### 0.3.0

- `for x in xs` iterates array elements
- `mylangc run` compiles and executes in one step
- Golden stdout tests via CTest (`tests/golden/`, `tests/run_golden.ps1`)
- Example `examples/array_for.myl`

### 0.2.0

- C++ compiler (`mylangc`) replaces the Python prototype
- `for i in lo..hi`, `break`, `continue`, `pass`
- Arrays, `len`, index load/store
- String concatenation; string `==` / `!=`
- Compound assignment `+= -= *= /=`
- Short-circuit `and` / `or`
- `assert`
- Trailing commas in params / args / array literals
- Runtime bounds checks on array index
- This language reference + doc-sync rule

### 0.1.0

- Initial Python prototype: `def`/`end`, `if`/`while`, inference, LLVM IR, `print`
