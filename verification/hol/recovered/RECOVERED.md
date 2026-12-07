# Recovered proof fragments -- written, not yet machine-checked

This directory preserves two Isabelle/HOL proof fragments that were drafted
for the session theories and survived the loss of the build working tree.
They are committed as recovery artifacts so the drafting work is not lost
again. They are NOT spliced into the theories yet, and no proof is claimed
beyond what is written down (verification.md section 2.3: no false proofs;
theory headers: an honest `sorry` is the sanctioned unfinished marker).

## Provenance

- The fragments were recovered from session working artifacts after the
  build sandbox was recycled. The compiler working tree that contained the
  in-progress splice was lost with it; only these drafts survived.
- Isabelle/HOL is not installed in this environment (the theories' status
  headers state the same). No fragment below has been machine-checked, and
  the `sorry` markers in the theories stand until an `isabelle build -D
  verification/hol` run passes with the fragments spliced in.

## Fragment 1: `widened_product_monotonicity_fragment.txt`

Target theory: `TetherCheckedArithmetic.thy`. Splice point: replace the
`lemma widened_product_monotonicity` statement and its `sorry` (the last
entry of the "Missing lemmas" section) and everything after it through the
end of the file, keeping every earlier section unchanged. The fragment
restates `smul_equivalence` and adds a new `checked_arithmetic_agreement`
theorem assembling all six agreement theorems.

Known gaps that must be closed before the fragment can be checked:

- The proof references support lemmas that the theory does not yet define:
  `modulus_two_half`, `modulus_ge_two`, `modulus_sq`, `prod_bound`,
  `mm_ge_hh_ge_M`, `int_mod_small`, `int_div_pos`, `int_div_unique`. Their
  statements and proofs were lost with the working tree and must be
  re-derived from `modulus_def` / `half_def` / `range_u_def` / `range_s_def`.
- One premise reference inside the `?p < modulus w` sub-case cites an
  unbound fact (`True'`); it must be re-bound to the enclosing case fact
  before the fragment can elaborate.

## Fragment 2: `frame_bounds_disjointness_fragment.txt`

Target theory: `TetherArena.thy`. Splice point: replace `theorem
frame_bounds` and its `sorry` through the end of the file. The fragment
proves `frame_bounds` by the documented induction, adds the `frames_ordered`
vocabulary with `ordered_implies_disjoint`, proves `all_frames_offset_ge`,
and re-proves `frames_pairwise_disjoint` through the ordered form.

Known gaps that must be closed before the fragment can be checked:

- The fragment redefines `frames_disjoint` over `(int x request)` while the
  theory's `frame_list` emits `(nat x request)` pairs; the two definitions
  must be re-typed to `nat` so the spliced statements elaborate.
- `frames_pairwise_disjoint` gains a
  `valid: "\<forall>r \<in> set rs. valid_request r"` precondition and calls
  `alloc_step_success_monotone` with a second premise; the theory's
  one-premise lemma must gain the matching premise (or the call must be
  re-cut), and `valid_request` itself must be defined in the theory.
- The fragment still depends on `align_up_monotone` (open in the theory)
  through the success-monotone premise.

## Rule for splicing

A fragment may replace a `sorry` only when `isabelle build -D
verification/hol` completes with the fragment in place and the resulting
`sorry` count in that theory drops by exactly the discharged markers. Until
then the fragments stay here, clearly separated from the checked material.
