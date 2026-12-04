# Hot-path benchmark evidence (13.1)

## Lexer throughput (benches/hot/lexer_bench.cpp)

Deterministic synthetic corpus, 4 MiB, 774,548 tokens, zero diagnostics,
five timed runs on the pinned release build (g++ 14.2, LLVM 23.1.7 tree,
x86_64).

| metric | value |
| --- | --- |
| best run | 0.057857 s |
| best throughput | 13,387,202 tokens/s |
| best bandwidth | 69.13 MiB/s |
| median run | 0.057940 s |
| median throughput | 13,368,069 tokens/s |
| median bandwidth | 69.03 MiB/s |

Reproduce: `cmake --build build --target lexer_bench && ./build/lexer_bench`.

## Driver pipeline

End-to-end `tetherc --emit=ir` over tests/golden/fixtures/hello.tth is
byte-identical across repeated runs at every optimization level O0-O3
(the codegen test suite pins this), and object emission produces a
1.1 KB ELF relocatable for the control-flow fixture.
