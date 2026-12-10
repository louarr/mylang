# mylang language reference

**Status:** living document. Any change to syntax, semantics, builtins, types, or the compiler pipeline **must** update this file in the same change. See `.cursor/rules/language-docs.mdc`.

**Compiler:** `mylangc` (C++20) → LLVM IR → native executable via `clang`.

---

## 1. Design goals

- Python-like expression and statement vocabulary
- Blocks closed with `end` — **not** indentation-sensitive
- **No colons** after `def` / `if` / `elif` / `else` / `while` / `for`
- Local type inference (no type annotations in the current language)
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
| `42`, `0` | `int` | decimal integers |
| `3.14`, `0.5` | `float` | requires digits on both sides of `.` today (`1.` / `.5` are **not** accepted) |
| `"hello"`, `'x'` | `str` | escapes: `\n` `\t` `\\` and the quote character |
| `true` / `false` | `bool` | |

### 2.6 Operators and punctuators

```text
( ) [ ] , ..
=  +=  -=  *=  /=
+  -  *  /  %
==  !=  <  >  <=  >=
```

`..` is used only in `for` ranges.

---

## 3. Program structure

A program is a sequence of **top-level function definitions**. There is no top-level executable code outside functions.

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

Types are inferred. There is no surface syntax for annotations yet.

| Type | Description | LLVM lowering (current) |
|------|-------------|-------------------------|
| `int` | 32-bit signed integer | `i32` |
| `float` | IEEE-754 double | `double` |
| `bool` | boolean | `i1` |
| `str` | null-terminated UTF-8 C string | `ptr` |
| `[T]` | homogeneous array | `%Array = { i32 len, ptr data }` |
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
- Function parameter and return types are inferred from use (monomorphic)

---

## 5. Expressions

Precedence (high → low):

1. Primary: literals, names, `(…)`, `[…]`
2. Postfix: call `f(…)`, index `a[i]`
3. Unary: `-x`, `not x`
4. `* / %`
5. `+ -` (also string concatenation for `str + str`)
6. Comparisons: `== != < > <= >=`
7. `and`
8. `or`

### 5.1 Calls

```text
f(a, b)
print(x)
len(xs)
assert(cond)
```

Trailing commas are allowed in argument lists.

### 5.2 Arrays

```text
let xs = [1, 2, 3,]
xs[0]
xs[i] = 9
len(xs)
```

- Indexing is 0-based
- Out-of-range index aborts the program at runtime
- Arrays are heap-allocated; element type is homogeneous

### 5.3 Strings

```text
"hello " + "world"
"a" == "a"
"a" != "b"
```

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

## 7. Functions

```text
def add(a, b)
  return a + b
end
```

- Parameters are positional only
- Trailing commas allowed in parameter lists
- Recursion is allowed
- Nested function definitions are **not** supported
- Closures are **not** supported

---

## 8. Builtins

| Builtin | Signature (conceptual) | Behavior |
|---------|------------------------|----------|
| `print(x)` | `(int\|float\|bool\|str) -> void` | print value and a newline |
| `len(a)` | `([T]) -> int` | array length |
| `assert(cond)` | `(bool) -> void` | if `cond` is false, print a message and exit with code `1` |

---

## 9. Runtime / ABI notes

- Entry point is LLVM `@main` returning `i32`
- Uses libc: `printf`, `malloc`, `memcpy`, `strlen`, `strcmp`, `exit`
- Target triple is left unset so `clang` selects the host triple
- No garbage collector; arrays/strings from `+` / literals that allocate are not freed (acceptable for current scope)

---

## 10. Compiler interface

```text
mylangc build <file.myl> -o <out.exe> [--emit-ir <out.ll>]
mylangc ir <file.myl> [-o <out.ll>]
mylangc run <file.myl>
```

- `build` / `ir`: compile only  
- `run`: compile to a temp executable, execute it, and propagate the process exit code (program stdout/stderr pass through)

Pipeline: lex → parse → typecheck/infer → emit LLVM IR → `clang -O2` link.

---

## 11. Explicit non-goals (current)

Not implemented (document when added):

- Modules / imports
- Classes / structs / enums
- Generics / polymorphism beyond monomorphic inference
- Type annotations
- Closures / nested `def`
- Dictionaries / sets
- Exceptions
- Parallelism
- Package manager

---

## 12. Changelog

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
