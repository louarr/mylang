# mylang

A small compiled language with **Python-like** expression forms, but blocks are closed with **`end`** instead of indentation, and control/`def` headers have **no colons**.

**Language reference (canonical):** [`docs/LANGUAGE.md`](docs/LANGUAGE.md)  
That document must stay in sync with every language or compiler change (enforced by `.cursor/rules/language-docs.mdc`).

The compiler is **C++20** (`mylangc`): type inference → **LLVM IR** → native executable via **clang**.

## Build the compiler

Requires CMake, a C++20 compiler (`g++` or a recent `clang++`), and LLVM `clang` for linking programs.

```bash
cmake -S . -B build-cpp -G Ninja -DCMAKE_CXX_COMPILER=g++
cmake --build build-cpp
```

> On Windows with a new MSVC STL, LLVM 18 `clang++` may fail the host STL version check; MinGW `g++` (or a newer clang) works for building `mylangc`.

## Project layout

- `src/` — C++20 compiler (`mylangc`) and C runtime (`src/runtime/`)
- `lib/` — 50 standard library modules (bare imports `import str`, `import mail`, `import tar`, `import ws`, `import bin`, `import alloc`, `import bits`, `import mmap`, `import ringbuf`, `import gui`, etc., resolved globally from any directory)
- `examples/` — curated example programs (`hello`, `factorial`, `features`, `ws_echo`, `pe_inspect`, `pe_studio`, `gui_counter`, Win32 demos)
- `tests/golden/` — positive golden tests (`.myl` + `.out`)
- `tests/fail/` — negative compile-fail tests (`bad_*.myl`)
- `docs/` — language specification (`docs/LANGUAGE.md`), standard library reference (`docs/STDLIB.md`), and project manifest reference (`docs/MANIFEST.md`)

## Compile a program

```bash
./build-cpp/mylangc build examples/hello.myl -o out/hello.exe
./out/hello.exe

./build-cpp/mylangc run examples/factorial.myl
./build-cpp/mylangc check examples/features.myl
./build-cpp/mylangc build examples/gui_counter.myl -o out/gui_counter.exe
./build-cpp/mylangc ir examples/hello.myl -o out/hello.ll
```

FFI overview: [`docs/LANGUAGE.md`](docs/LANGUAGE.md) sections 3.2–3.3 (`extern def`, `link`, `dlopen` / `raw_call*`).

## Tests

```bash
ctest --test-dir build-cpp --output-on-failure
```

## Quick taste

```text
def main()
  let xs = [1, 2, 3,]
  xs[0] = 10
  for x in xs
    print(x)
  end
  for i in 0..len(xs)
    print(xs[i])
  end
  assert("hi" != "bye")
  print("hello " + "mylang")
  return 0
end
```

See [`docs/LANGUAGE.md`](docs/LANGUAGE.md) for full syntax, types, builtins, and changelog, [`docs/STDLIB.md`](docs/STDLIB.md) for all standard library modules, and [`docs/MANIFEST.md`](docs/MANIFEST.md) for `mylang.toml` project manifests.
