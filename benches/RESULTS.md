# Hot-path benchmark evidence (13.1)

## Lexer throughput (benches/hot/lexer_bench.cpp)

Deterministic synthetic corpus, 4 MiB, 774,548 tokens, zero diagnostics,
five timed runs on the pinned release build (g++ 14.2, LLVM 23.1.7 tree,
x86_64). Re-recorded after the verification-engine wave; the hot kernels
are unchanged and the numbers hold within run-to-run noise.

| metric | value |
| --- | --- |
| best run | 0.058643 s |
| best throughput | 13,207,784 tokens/s |
| best bandwidth | 68.21 MiB/s |
| median run | 0.058863 s |
| median throughput | 13,158,530 tokens/s |
| median bandwidth | 67.95 MiB/s |

Reproduce: `cmake --build build --target lexer_bench && ./build/lexer_bench`.

## Driver pipeline

End-to-end `tetherc --emit=ir` over tests/golden/fixtures/hello.tth is
byte-identical across repeated runs at every optimization level O0-O3
(the codegen test suite pins this), and object emission produces a
1.1 KB ELF relocatable for the control-flow fixture.
