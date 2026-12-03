# Tether Compiler

The Tether compiler converts Tether 0.1 source files (`.tth`) into checked
LLVM 23.1 intermediate representation and native objects. The language
semantics are defined by `design.md`; the coding standard enforced on this
repository is `standards.md` (CEP&CC 0.4); the verification standard is
`verification.md` (CEP-SMT-01).

## Pipeline

```
source bytes -> lexer (hot, CEP-0)
             -> parser (hot, CEP-0)
             -> name and type checking (cold, CEP-1)
             -> ownership, borrowing, initialization, destruction (cold, CEP-1)
             -> TIR construction (cold, CEP-1)
             -> LLVM 23.1 IR emission, pipeline, emission (cold, CEP-1)
```

There is no type inference, no implicit conversion, no implicit allocation,
and no implicit borrow. Every capability the language grants is written
down at the use site (TTH-001, TTH-017).

## Build

The toolchain is pinned: C++26 and LLVM 23.1.x only. No MLIR, no other
compiler frameworks.

```sh
# Debian/Ubuntu with apt.llvm.org
./scripts/setup-llvm-23.sh     # installs llvm-23-dev from apt.llvm.org
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

With the LLVM 23.1 release tree:

```sh
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/LLVM-23.1.0-Linux-X64
cmake --build build
```

Sanitizer builds: `-DMODE=asan`, `-DMODE=ubsan`, `-DMODE=tsan` (6.6).

## Repository layout

| Directory | Class | Purpose |
| --- | --- | --- |
| `include/tether/` | CC | Public headers shared by hot and cold code |
| `hot/` | CEP-0 | Lexer and parser kernels; no allocation after init |
| `cold/` | CEP-1 | Sema, TIR, LLVM emission, driver |
| `tools/cep_lint/` | CEP-2 | Mechanical enforcement of CEP&CC (chapter 50) |
| `tests/` | CEP-1 | Unit, conformance, property, fuzz, golden |
| `benches/` | CEP-0 evidence | Cycle-cost evidence for hot kernels |
| `config/` | CC | Named limits and feature gates |
| `docs/` | documentation | Rosetta registry and function documentation (chapter 68) |
| `doc/` | documentation | Component documents (documentation style guide) |
| `security/` | documentation | Threat model, trust boundaries, unsafe audit |
| `.cep/` | configuration | `cep_lint.json`, waivers |
| `scripts/` | CEP-2 | Setup and verification scripts |

## Enforcement

```sh
build/cep_lint .               # lint the repository
build/cep_lint --self-test     # rule scenarios in tools/cep_lint/tests/manifest.json
build/cep_lint --version       # tool and standard versions
```

`CEP-LINT-DOC-SYNC` keeps `standards.md` chapter 50 and `.cep/cep_lint.json`
in agreement in both directions; a rule on one side only is a failure.

## License

See `LICENSE`.
