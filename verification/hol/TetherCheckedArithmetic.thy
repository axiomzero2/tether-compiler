theory TetherCheckedArithmetic
  imports Main
begin

(* =========================================================================
   TetherCheckedArithmetic -- unbounded agreement of the compiler's
   checked-arithmetic overflow flags with the canonical mathematical
   overflow conditions.

   Property (harness property P1, CEP-SMT-01): for every machine input
   a, b of one integer sort -- width w, signed or unsigned -- the overflow
   flag the compiler's semantics computes agrees with the canonical flag:

     unsigned add:  a + b >= 2^w
     unsigned sub:  a - b < 0                (a - b >= 2^w is vacuous for
                                              machine inputs)
     unsigned mul:  a * b >= 2^w
     signed add:    a + b outside [-2^(w-1), 2^(w-1) - 1]
     signed sub:    a - b outside [-2^(w-1), 2^(w-1) - 1]
     signed mul:    a * b outside [-2^(w-1), 2^(w-1) - 1]

   This is the statement bounded SMT cannot reach: it quantifies over all
   machine inputs, not over the bounded exploration space of CEP-SMT-01
   section 2.2.

   Mirrored sources:
     cold/verify/verify_build.cpp   overflow_definition, encode_checked
                                    (predicate names tether_ovf_<op>_<s><w>)
     cold/codegen/llvm_emit.cpp     checked_* intrinsic selection
                                    (llvm.uadd/sadd/usub/ssub/umul/smul
                                    .with.overflow)

   Status: formalization artifact. NOT EXECUTED in this environment;
   Isabelle/HOL is not installed here. Independent checking requires
   `isabelle build -D verification/hol` (session ROOT in this directory).
   Every unfinished proof carries an explicit `sorry` preceded by a comment
   naming the missing lemma; an honest `sorry` is the sanctioned unfinished
   marker and no proof is claimed beyond what is written down.

   Encoding choice: machine integers are modeled as `int` constrained by
   explicit range guards (range_u, range_s), not by fixed-width word types.
   Rationale: the statements then quantify over mathematical integers and
   stay readable, and wrap-around is introduced explicitly by wrap_u and
   wrap_s, which mirror the two's-complement semantics the SMT-LIB BitVec
   encoding of verify_build.cpp fixes. The word-type encoding is the
   alternative; porting between the two encodings is itself an obligation
   and is not claimed here.

   What is claimed: the six agreement theorems of the last section, per
   operation and sort, for all machine inputs.
   What is assumed: w > 0; operands within the representable range (the
   machine input domain); two's-complement wrap semantics as defined by
   wrap_u / wrap_s; the sign bit of an in-range value is x < 0.
   What is excluded: the div/rem (divisor-is-zero) and shl (shift-range)
   trap predicates that overflow_definition also emits; the payload-level
   path splitting of encode_checked; the null-base and caller environment
   of codegen. The literal SMT text emitted for the multiply predicates is
   formalized separately (flag_emitted_umul) and is shown NOT equivalent to
   the canonical flag for the unsigned sort; see the note at that
   definition and the multiply note in README.md.
   What is proven here: the range and wrap lemmas, the unsigned subtraction
   agreement, the assembly of the unsigned and signed multiply agreement
   from the named missing lemmas, and the emitted-text counterexample.
   What remains unknown: everything behind a `sorry`; each such site names
   its missing lemma.
   ========================================================================= *)

section {* Machine ranges and two's-complement wrap *}

definition modulus :: "nat ⇒ int" where
  "modulus w = (2::int) ^ w"

definition half :: "nat ⇒ int" where
  "half w = modulus (w - 1)"

definition range_u :: "nat ⇒ int ⇒ bool" where
  "range_u w x ⟷ 0 ≤ x ∧ x < modulus w"

definition range_s :: "nat ⇒ int ⇒ bool" where
  "range_s w x ⟷ - half w ≤ x ∧ x < half w"

definition wrap_u :: "nat ⇒ int ⇒ int" where
  "wrap_u w x = x mod modulus w"

definition wrap_s :: "nat ⇒ int ⇒ int" where
  "wrap_s w x = (x + half w) mod modulus w - half w"

lemma modulus_pos: "0 < modulus w"
  by (simp add: modulus_def)

lemma half_pos:
  assumes "w > 0"
  shows "0 < half w"
  by (simp add: half_def modulus_def)

lemma wrap_u_range: "0 ≤ wrap_u w x ∧ wrap_u w x < modulus w"
  by (simp add: wrap_u_def modulus_def pos_mod_sign pos_mod_bound)

lemma wrap_u_id_small:
  assumes "0 ≤ x" and "x < modulus w"
  shows "wrap_u w x = x"
  using assms by (simp add: wrap_u_def)

section {* Canonical overflow flags *}

definition flag_canonical_uadd :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_canonical_uadd w a b ⟷ modulus w ≤ a + b"

definition flag_canonical_usub :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_canonical_usub w a b ⟷ a - b < 0"

definition flag_canonical_umul :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_canonical_umul w a b ⟷ modulus w ≤ a * b"

definition flag_canonical_sadd :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_canonical_sadd w a b ⟷ ¬ (- half w ≤ a + b ∧ a + b < half w)"

definition flag_canonical_ssub :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_canonical_ssub w a b ⟷ ¬ (- half w ≤ a - b ∧ a - b < half w)"

definition flag_canonical_smul :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_canonical_smul w a b ⟷ ¬ (- half w ≤ a * b ∧ a * b < half w)"

section {* Compiler flags, mirroring cold/verify/verify_build.cpp *}

definition flag_compiler_uadd :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_compiler_uadd w a b ⟷ wrap_u w (a + b) < a"
  (* verify_build.cpp unsigned add: (let ((r (bvadd a b))) (bvult r a)).
     The wrapped sum and the operand are both in [0, 2^w), where the
     unsigned bitvector comparison is exactly `<` over int. *)

definition flag_compiler_usub :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_compiler_usub w a b ⟷ a < b"
  (* verify_build.cpp unsigned sub: (bvult a b) on the operands. *)

definition flag_compiler_sadd :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_compiler_sadd w a b ⟷
    ((a < 0) ⟷ (b < 0)) ∧ (a < 0) ≠ (wrap_s w (a + b) < 0)"
  (* verify_build.cpp signed add: (and (= sign_a sign_b)
                                       (not (= sign_a sign_r))).
     The extract (w-1, w-1) sign bit of an in-range value is x < 0, and
     sign_r is the sign bit of the wrapped sum r = bvadd a b. *)

definition flag_compiler_ssub :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_compiler_ssub w a b ⟷
    ((a < 0) ≠ (b < 0)) ∧ (a < 0) ≠ (wrap_s w (a - b) < 0)"
  (* verify_build.cpp signed sub: (and (not (= sign_a sign_b))
                                       (not (= sign_a sign_r))). *)

section {* Widened products for multiply *}

definition low_half :: "nat ⇒ int ⇒ int" where
  "low_half w p = p mod modulus w"

definition high_half_u :: "nat ⇒ int ⇒ int" where
  "high_half_u w p = p div modulus w"

definition flag_compiler_umul :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_compiler_umul w a b ⟷ high_half_u w (a * b) ≠ 0"
  (* verify_build.cpp unsigned mul at the semantics level the source
     documents (CEP:ASSUMES: the widened-product definition covers signed
     and unsigned multiply uniformly): the zero-extended product must fit
     in w bits, i.e. its high half must be zero. *)

definition flag_compiler_smul :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_compiler_smul w a b ⟷
    high_half_u w ((a * b) mod modulus (w + w))
      ≠ (if half w ≤ low_half w (a * b) then modulus w - 1 else 0)"
  (* verify_build.cpp signed mul: the high w bits of the 2w-bit product
     pattern must equal the sign extension of the low half's top bit --
     the all-ones pattern 2^w - 1 when that bit is set, zero otherwise. *)

section {* The literal emitted text for multiply *}

definition flag_emitted_umul :: "nat ⇒ int ⇒ int ⇒ bool" where
  "flag_emitted_umul w a b ⟷
    high_half_u w (a * b) ≠ (if half w ≤ low_half w (a * b) then 1 else 0)"
  (* The SMT text overflow_definition emits for the multiply predicates
     compares the w-bit high half of the widened product against
     (ite (= low_msb #b1) ((_ ext w) #b1) (_ bv0 (2 * w))). As emitted, the
     two reference terms have width w + 1 and 2 * w against a w-bit high
     half, so the query text is not sort-consistent. flag_emitted_umul
     records the value-level reading of that comparison with the one
     widened to a full-width reference. For the unsigned sort this reading
     does not reproduce the canonical zero reference, as the next lemma
     records; reconciling the emitted text is an obligation of harness
     property P1 before multiply agreement may be claimed for the emitted
     queries. *)

lemma emitted_umul_not_canonical:
  "flag_emitted_umul 8 1 200 ∧ ¬ flag_canonical_umul 8 1 200"
  by eval

section {* Missing lemmas -- stated, not discharged here *}

lemma mod_double_interval:
  assumes "0 < m" and "m ≤ x" and "x < 2 * m"
  shows "x mod m = x - m"
  (* The single-wrap reduction the unsigned agreement theorems need; the
     proof for int runs through the Euclidean division bounds, which this
     artifact does not assemble. *)
  (* missing lemma: mod_double_interval -- x mod m = x - m for 0 < m <= x < 2 * m *)
  sorry

lemma wrap_s_id_small:
  assumes "w > 0" and "- half w ≤ x" and "x < half w"
  shows "wrap_s w x = x"
  (* The signed wrap fixes in-range values; the proof needs the halving
     identity modulus w = 2 * half w together with the mod bounds. *)
  (* missing lemma: wrap_s_id_small -- wrap_s w x = x for - half w <= x < half w *)
  sorry

lemma same_sign_sum_bounds:
  assumes "w > 0" and "range_s w a" and "range_s w b" and "(a < 0) ⟷ (b < 0)"
  shows "wrap_s w (a + b) = a + b ⟷ (- half w ≤ a + b ∧ a + b < half w)"
  (* For same-sign machine operands the wrapped sum equals the mathematical
     sum exactly when it stays in the signed range; this is the heart of
     the signed add agreement. *)
  (* missing lemma: same_sign_sum_bounds -- wrapped sum exact iff the sum stays in range *)
  sorry

lemma sign_split_difference_bounds:
  assumes "w > 0" and "range_s w a" and "range_s w b" and "(a < 0) ≠ (b < 0)"
  shows "wrap_s w (a - b) = a - b ⟷ (- half w ≤ a - b ∧ a - b < half w)"
  (* Analogue of same_sign_sum_bounds for mixed-sign subtraction. *)
  (* missing lemma: sign_split_difference_bounds -- wrapped difference exact iff in range *)
  sorry

lemma high_half_nonzero_bounded_product:
  assumes "0 ≤ p"
  shows "high_half_u w p ≠ 0 ⟷ modulus w ≤ p"
  (* For a nonnegative product the high half of the widened product is
     nonzero exactly when the product reaches the modulus. *)
  (* missing lemma: high_half_nonzero_bounded_product -- p div 2^w nonzero iff 2^w <= p, for p >= 0 *)
  sorry

lemma widened_product_monotonicity:
  assumes "w > 0" and "range_s w a" and "range_s w b"
  shows "(high_half_u w ((a * b) mod modulus (w + w))
            ≠ (if half w ≤ low_half w (a * b) then modulus w - 1 else 0))
         ⟷ (a * b < - half w ∨ half w ≤ a * b)"
  (* The high half of the 2w-bit product pattern matches the sign-extension
     reference exactly when the mathematical product stays in the signed
     range; the argument is a monotonicity case analysis over the product
     magnitude, and this artifact does not assemble it. The lemma is stated
     here as widened_product_monotonicity and consumed by smul_equivalence. *)
  (* missing lemma: monotonicity of the widened product -- pattern reference matches iff product stays in range *)
  sorry

section {* The unbounded agreement statement *}

theorem uadd_equivalence:
  assumes w_pos: "w > 0"
    and range_a: "range_u w a"
    and range_b: "range_u w b"
  shows "flag_compiler_uadd w a b ⟷ flag_canonical_uadd w a b"
proof -
  (* Proof sketch.
     Case a + b < modulus w: wrap_u w (a + b) = a + b (wrap_u_id_small),
     so the compiler flag reduces to a + b < a, which is false because
     b >= 0; the canonical flag is false by the case assumption.
     Case modulus w <= a + b: the range guards force a + b < 2 * modulus w,
     so wrap_u w (a + b) = a + b - modulus w (mod_double_interval), and
     a + b - modulus w < a holds exactly because b < modulus w; the
     compiler flag and the canonical flag are both true.
  *)
  (* missing lemma: mod_double_interval (stated above, still open) *)
  sorry
qed

theorem usub_equivalence:
  assumes w_pos: "w > 0"
    and range_a: "range_u w a"
    and range_b: "range_u w b"
  shows "flag_compiler_usub w a b ⟷ flag_canonical_usub w a b"
  by (simp add: flag_compiler_usub_def flag_canonical_usub_def)

theorem umul_equivalence:
  assumes w_pos: "w > 0"
    and range_a: "range_u w a"
    and range_b: "range_u w b"
  shows "flag_compiler_umul w a b ⟷ flag_canonical_umul w a b"
proof -
  from range_a range_b have nonneg: "0 ≤ a * b" by (simp add: range_u_def)
  show ?thesis
    unfolding flag_compiler_umul_def flag_canonical_umul_def
    using high_half_nonzero_bounded_product[OF nonneg] by simp
qed

theorem sadd_equivalence:
  assumes w_pos: "w > 0"
    and range_a: "range_s w a"
    and range_b: "range_s w b"
  shows "flag_compiler_sadd w a b ⟷ flag_canonical_sadd w a b"
proof -
  (* Proof sketch.
     Mixed signs: the first conjunct of the compiler flag is false, and the
     mathematical sum of an in-range nonnegative and an in-range negative
     operand lies in (-2^(w-1), 2^(w-1)), so the canonical flag is false as
     well (wrap_s_id_small makes the wrapped sum exact there).
     Same sign, both nonnegative: the sum lies in [0, 2^w) and overflows
     exactly when it reaches 2^(w-1); then the wrapped sum is sum - 2^w
     with a clear sign bit while the operands' sign bit is clear, so the
     compiler flag fires exactly then (same_sign_sum_bounds).
     Same sign, both negative: mirror image; the wrapped sum is sum + 2^w
     with a clear sign bit exactly when sum < -2^(w-1).
  *)
  (* missing lemma: same_sign_sum_bounds (stated above, still open) *)
  sorry
qed

theorem ssub_equivalence:
  assumes w_pos: "w > 0"
    and range_a: "range_s w a"
    and range_b: "range_s w b"
  shows "flag_compiler_ssub w a b ⟷ flag_canonical_ssub w a b"
proof -
  (* Proof sketch.
     Mixed signs: the first conjunct of the compiler flag is true; the
     difference overflows exactly when it leaves the signed range, and in
     that case the wrapped difference has the opposite sign bit from a
     (sign_split_difference_bounds), so the second conjunct coincides with
     the canonical flag.
     Same signs: the difference always stays in range, the first conjunct
     is false, and the canonical flag is false.
  *)
  (* missing lemma: sign_split_difference_bounds (stated above, still open) *)
  sorry
qed

theorem smul_equivalence:
  assumes w_pos: "w > 0"
    and range_a: "range_s w a"
    and range_b: "range_s w b"
  shows "flag_compiler_smul w a b ⟷ flag_canonical_smul w a b"
  unfolding flag_compiler_smul_def flag_canonical_smul_def
  using widened_product_monotonicity[OF w_pos range_a range_b] by simp

theorem checked_arithmetic_agreement:
  assumes w_pos: "w > 0"
    and rua: "range_u w ua" and rub: "range_u w ub"
    and rsa: "range_s w sa" and rsb: "range_s w sb"
  shows "(flag_compiler_uadd w ua ub ⟷ flag_canonical_uadd w ua ub)
       ∧ (flag_compiler_usub w ua ub ⟷ flag_canonical_usub w ua ub)
       ∧ (flag_compiler_umul w ua ub ⟷ flag_canonical_umul w ua ub)
       ∧ (flag_compiler_sadd w sa sb ⟷ flag_canonical_sadd w sa sb)
       ∧ (flag_compiler_ssub w sa sb ⟷ flag_canonical_ssub w sa sb)
       ∧ (flag_compiler_smul w sa sb ⟷ flag_canonical_smul w sa sb)"
proof (intro conjI)
  show "flag_compiler_uadd w ua ub ⟷ flag_canonical_uadd w ua ub"
    using uadd_equivalence[OF w_pos rua rub] .
  show "flag_compiler_usub w ua ub ⟷ flag_canonical_usub w ua ub"
    using usub_equivalence[OF w_pos rua rub] .
  show "flag_compiler_umul w ua ub ⟷ flag_canonical_umul w ua ub"
    using umul_equivalence[OF w_pos rua rub] .
  show "flag_compiler_sadd w sa sb ⟷ flag_canonical_sadd w sa sb"
    using sadd_equivalence[OF w_pos rsa rsb] .
  show "flag_compiler_ssub w sa sb ⟷ flag_canonical_ssub w sa sb"
    using ssub_equivalence[OF w_pos rsa rsb] .
  show "flag_compiler_smul w sa sb ⟷ flag_canonical_smul w sa sb"
    using smul_equivalence[OF w_pos rsa rsb] .
qed

end
