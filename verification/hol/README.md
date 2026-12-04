# HOL Verification Artifacts

Isabelle/HOL theories for the unbounded statements behind the bounded SMT
harness (CEP-SMT-01, `verification.md`). The harness carries the E1/E2
evidence for properties P1 through P4 (`verification/run_verification.py`,
properties in `verification/properties/`); the theories in this directory
carry the E4-class obligations that a bounded search cannot reach
(verification.md section 9).

## Status

**Formalization artifact. Not executed in this environment.**

Isabelle/HOL is not installed here; nothing in this directory has been
checked by a proof assistant. Every unfinished proof carries an explicit
`sorry` marker preceded by a comment naming the missing lemma. No proof is
claimed beyond what is written down. Independent checking requires an
Isabelle session:

```sh
isabelle build -D verification/hol
```

The session `ROOT` in this directory lists the four theories with `HOL` as
the parent session. A successful build still reports every `sorry` as an
unfinished proof. These theories target E4 (Unbounded Proof) and currently
carry explicit `sorry` markers; until every marker is discharged they
contribute **no evidence class beyond E2** -- the bounded verification
results of the SMT harness. A bounded UNSAT result MUST NOT be promoted to
E4 (verification.md sections 9 and 10), and neither may a theory that still
carries `sorry`.

## Theories

| Theory | Formalizes | Mirrors | Harness property |
| --- | --- | --- | --- |
| `TetherCheckedArithmetic.thy` | Agreement of the compiler's checked-arithmetic overflow flags with the canonical mathematical overflow conditions, per operation and sort, for all machine inputs | `cold/verify/verify_build.cpp` (`overflow_definition`, `encode_checked`), `cold/codegen/llvm_emit.cpp` (`checked_*` intrinsic selection) | P1 |
| `TetherArena.thy` | The bump allocator as a list-of-allocations walk: frame bounds, pairwise frame disjointness, failure transactionality | `include/tether/core/arena.hpp` (`BumpArena::allocate`) | P2 |
| `TetherInterner.thy` | FNV-1a over byte lists, power-of-two bucketing, chained insertion: no false negatives, distinct keys to distinct ids | `hot/lexer/interner.cpp` (`fnv1a_hash`, `Interner::intern`, `Interner::view`) | P3 |
| `TetherTermination.thy` | The `decreases` clause of TTH-006: obligation shape, the well-founded induction a discharge licenses, a representative structural measure | `design.md` (TTH-006 section 4), `cold/verify/verify_build.cpp` (obligation generation) | Profile B/C obligations |

## Per-theory status

The honest status header is repeated per theory. Each theory header states
the property, the mirrored source paths, the encoding choice, and exactly
what is claimed, assumed, excluded, proven here, and unknown.

### TetherCheckedArithmetic.thy

Formalization artifact. Not executed in this environment. Isabelle/HOL is
not installed here; checking requires `isabelle build -D verification/hol`
with the session `ROOT` in this directory.

- Claimed: for all machine inputs (width `w > 0`, operands in the
  representable range), compiler flag if and only if canonical flag per
  operation and sort. Unsigned: add `a + b >= 2^w`, sub `a - b < 0`, mul
  `a * b >= 2^w`. Signed: add/sub/mul outside `[-2^(w-1), 2^(w-1) - 1]`.
- Encoding: machine integers as `int` with explicit range guards; wrap
  introduced by `wrap_u` / `wrap_s`; rationale and the word-type
  alternative documented in the theory header.
- Assumed: the two's-complement semantics of the SMT-LIB BitVec encoding
  fixed by `verify_build.cpp`; nothing about the caller's payload paths.
- Excluded: the div/rem (divisor zero) and shl (shift range) trap
  predicates; the `encode_checked` path splitting; pointer-level concerns.
- Proven here: range and wrap lemmas, unsigned subtraction agreement,
  multiply agreement assembled from the named missing lemmas, and the
  emitted-text counterexample below.
- Unknown: everything behind a `sorry` (9 markers); each site names its
  missing lemma.

Multiply note. `overflow_definition` in `cold/verify/verify_build.cpp`
emits the multiply predicates by comparing the w-bit high half of the
widened product against `(ite (= low_msb #b1) ((_ ext w) #b1)
(_ bv0 (2w)))`. As emitted, the reference terms have width `w + 1` and
`2w` against a w-bit high half, so the query text is not sort-consistent,
and for the unsigned sort the reference branch does not reproduce the
canonical zero reference. `TetherCheckedArithmetic.thy` formalizes the
widened-product semantics the source documents (CEP:ASSUMES: the
widened-product definition covers signed and unsigned multiply uniformly)
and records the deviation as `flag_emitted_umul` with the proven
counterexample `emitted_umul_not_canonical`. Property P1 must be re-run
against repaired emitted text before multiply agreement is claimed for the
emitted queries.

Unfinished proofs (9): `mod_double_interval`, `wrap_s_id_small`,
`same_sign_sum_bounds`, `sign_split_difference_bounds`,
`high_half_nonzero_bounded_product`, `widened_product_monotonicity`
(missing lemma: monotonicity of the widened product), `uadd_equivalence`,
`sadd_equivalence`, `ssub_equivalence`.

### TetherArena.thy

Formalization artifact. Not executed in this environment. Isabelle/HOL is
not installed here; checking requires `isabelle build -D verification/hol`
with the session `ROOT` in this directory.

- Claimed: for every request list and capacity -- bounds (every frame
  within `[base, base + capacity)`, in the offset model
  `offset + size <= capacity`), pairwise frame disjointness (ownership),
  and failure transactionality (a failed allocation leaves the used cursor
  unchanged).
- Model: the used cursor as the allocator state; `align_up` is the C mask
  expression `(cursor + a - 1) AND NOT (a - 1)` formalized over naturals;
  the walk is the fold of one allocation step over the request list.
- Assumed: the used-cursor invariant `used <= capacity`; the base pointer
  is aligned to every requested alignment (the documented environmental
  contract of `reserve`).
- Excluded: the null-base case, pointer reconstruction, the `make()`
  wrappers, the interner's reserve-time allocations.
- Proven here: step-level lemmas (failure inertness, capacity bound,
  success bounds) and the used-cursor bound over the whole walk.
- Unknown: the three main inductions, each behind a named missing lemma
  (6 markers).

Unfinished proofs (6): `align_up_mask_equivalence`, `align_up_monotone`,
`alloc_step_success_monotone`, `frame_bounds` (missing lemma:
`frame_list_step_case`), `frames_pairwise_disjoint` (missing lemma:
`frame_chain_monotonicity`), `failed_request_inert_in_run` (missing lemma:
`used_threading_through_prefix`).

### TetherInterner.thy

Formalization artifact. Not executed in this environment. Isabelle/HOL is
not installed here; checking requires `isabelle build -D verification/hol`
with the session `ROOT` in this directory.

- Claimed: no false negatives (a stored key is always found while present;
  the interner has no removal, so presence is monotone) and uniqueness
  (distinct keys map to distinct ids), for every operation list.
- What is NOT assumed: hash injectivity. FNV-1a collisions may place
  distinct keys in one bucket; the chain walk's full byte comparison --
  `entry_matches` -- is what keeps their ids apart.
- Model: FNV-1a as a left fold with the uint64 wrap made explicit per
  step; `bucket = hash mod 2^k` for k bucket bits (the C's
  `hash AND (bucket_count - 1)` is the mask form); one entry list filtered
  by `entry_matches` stands in for the per-bucket next-pointer chains;
  scan order is irrelevant under the no-duplicate invariant
  (`distinct_entry_ids`, open).
- Excluded: `reserve` and its failure paths, the empty-key case (the
  reserved id 0), the `k_max_string_bytes` and `k_max_interner_entries`
  guards (covered abstractly by the capacity parameter), the `view`
  round-trip.
- Proven here: step-level lemmas (a hit is a no-op returning the stored
  id; a miss with room extends the table; the fresh key is found after its
  insert; lookups of other keys are stable).
- Unknown: the two run-level inductions, the mask/mod equivalence, and the
  find-extraction lemma (5 markers).

Unfinished proofs (5): `mask_mod_equivalence`,
`interner_lookup_compares_bytes` (missing lemma: `find_Some_extract`),
`no_false_negative` (missing lemma: `run_table_threading`),
`table_ids_injective_on_bytes` (missing lemma: `distinct_entry_ids`),
`distinct_keys_distinct_ids` (missing lemmas: `distinct_entry_ids`,
`run_table_threading`).

### TetherTermination.thy

Formalization artifact. Not executed in this environment. Isabelle/HOL is
not installed here; checking requires `isabelle build -D verification/hol`
with the session `ROOT` in this directory.

- Claimed: the TTH-006 `decreases` obligation shape
  (`measure_decreases m calls`), the well-foundedness of a discharged
  obligation, the induction principle it licenses, the equivalence with
  the absence of infinite call chains, a representative structural
  instance (term size over a term datatype with direct-subterm call
  edges), and the transfer of a discharge to any extracted call graph
  included in the source graph (locale `decreases_pipeline`).
- Assumed: nothing beyond the definitions; the representative instance
  covers structural-size measures only (lexicographic and
  accumulated-state measures named by real decreases clauses are outside
  this artifact).
- Excluded: the compiler's obligation generator and its report, the
  TIR-level call-graph extraction, partial correctness of the functions.
- Proven here: the well-foundedness bridge, the induction principle, the
  no-infinite-chain formulation, the representative instance, and the
  discharge-transfer lemmas.
- Unknown: the bridge from the verifier's `discharged` report to the
  recursion graph of the contracted function (1 marker).

Unfinished proofs (1): `verifier_report_soundness` (missing lemma:
`report_soundness_bridge`).

## Evidence classification

| Class | Meaning | Where it stands |
| --- | --- | --- |
| E0 | Unverified | Baseline for any property without a formal search or proof |
| E1 | Bounded Search | Counterexample searches within explicit bounds |
| E2 | Bounded Verification | All modeled paths within the stated bounds satisfy the property; the harness results for P1-P4 |
| E3 | Invariant Verification | Property established via verified invariants under documented assumptions |
| E4 | Unbounded Proof | Property proven for the entire specified mathematical domain; the target of these theories |

These theories target E4 and currently carry explicit `sorry` markers.
Until discharged they contribute no evidence class beyond E2 (the bounded
SMT results). Discharging a `sorry` moves the corresponding statement to
the class its proof actually establishes, under the assumptions the theory
header states -- never further.

## Scope

The theories model selected contracts at the semantics level, not the
payload trees the verifier walks: `encode_checked` path splitting, the
trap predicates, `reserve`, `Interner::view`, and the null-base
environment are outside these artifacts, as recorded per theory. Where a
model abstracts source structure (the interner's per-bucket chains, the
allocator's absolute-address arithmetic), the abstraction and its
justification are documented at the definition.

## Reproduction

```sh
isabelle build -D verification/hol
```

Session contents (`verification/hol/ROOT`):

```
session TetherHOL = HOL +
  options [document = false]
  theories
    TetherCheckedArithmetic
    TetherArena
    TetherInterner
    TetherTermination
```

A build that completes with `sorry` warnings proves only the lemmas that
carry real proofs; the theory headers and this file state the resulting
evidence class honestly.
