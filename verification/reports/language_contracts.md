CEP-SMT VERIFICATION REPORT

Target: verification/fixtures/divide.tth :: divide(i64, i64) -> i64, effects {}, requires denominator != 0_i64, ensures result == numerator / denominator
Property: language-contract discharge: every obligation emitted by tetherc --emit=obligations --profile=B for the fixture is encoded and its query is UNSAT on both solvers
Profile: B (obligation generation; queries solved as emitted)

Solver: z3 (CLI subprocess) and cvc5 (Python API), independent dual-run cross-check
Solver Version: z3 5.4.2 / cvc5 1.4.2-modified
Translation Engine: tetherc 0.1.0 (cold/verify/verify_build.cpp bounded symbolic encoder) --emit=obligations --obligations=verification/.artifacts/obligations --profile=B; the emitted .smt2 files are solved unmodified by both solvers

Maximum Steps: 50
Maximum Path Conditions: 50
Maximum Loop Iterations: 10
Solver Timeout: 30 seconds
Memory Limit: 512 MiB

Result: UNSAT (1/1 encoded obligations discharged; translation_failures=0; bound_limited=0; cross-check: every obligation query run on z3 and cvc5 with identical UNSAT classifications)

Explored Paths: one bounded walk per contracted function; one violation query per ensures clause and return path (path conditions: the requires assumptions plus the no-overflow guards of the body's checked operations)
Pruned Paths: panic continuations diverge and produce no return path, so no return-path query covers them (encoder contract of cold/verify/verify_build.cpp)
Unexplored Paths: paths beyond the 50-step/50-path-condition walk bounds; loops and match are bounded out of the 0.1 encoding subset

Counterexample: none (UNSAT discharge per obligation)
Minimized Counterexample: none

Assumptions: authorized requires assumptions from the manifest: denominator != 0_i64 (divide)
Limitations: the obligations come from the bounded 0.1 encoding subset of cold/verify/verify_build.cpp (literals, arithmetic, comparison, let/assign, if, return; match and loops are bounded out; termination obligations are HOL targets, not SMT queries); the obligations directory verification/.artifacts/obligations is cleaned and recreated by every harness run; evidence class: E2 bounded verification per obligation (never E3/E4)

Reproduction Command: build/tetherc verification/fixtures/divide.tth --emit=obligations --obligations=verification/.artifacts/obligations --profile=B && z3 -T:30 -smt2 verification/.artifacts/obligations/divide.ensures.1.smt2
