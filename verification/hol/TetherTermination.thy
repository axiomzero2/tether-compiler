theory TetherTermination
  imports Main
begin

(* =========================================================================
   TetherTermination -- the decreases clause of TTH-006.

   Property: for a representative decreasing measure -- a natural-number
   structural measure on loop-free recursive structure -- the discharge of
   a decreases obligation is exactly the statement that the measure
   strictly decreases on every direct recursive call, and a discharged
   obligation licenses well-founded induction over the call structure.
   This is the E4-class form of the Profile B and Profile C termination
   obligations (design.md, TTH-006 section 4.2/4.3: the contract keywords
   includes `decreases`; a contract has a defined meaning regardless of
   whether proof is enabled).

   Mirrored sources:
     design.md                     TTH-006 section 4 (contracts, profiles)
     cold/verify/verify_build.cpp  obligation generation for Profile B and
                                   Profile C functions
     verification.md               evidence classes E2 and E4 (section 9)

   Status: formalization artifact. NOT EXECUTED in this environment;
   Isabelle/HOL is not installed here. Independent checking requires
   `isabelle build -D verification/hol` (session ROOT in this directory).
   Every unfinished proof carries an explicit `sorry` preceded by a comment
   naming the missing lemma.

   Model: the obligation shape is measure_decreases m calls over a call
   graph whose edges are (caller, callee) pairs, one per direct recursive
   call site. A representative instance formalizes the structural measure:
   a term datatype, its size, and the direct-subterm call edges. The
   licensed principle is well-founded induction along the swapped call
   graph, plus the absence of infinite call chains.

   What is claimed: discharged obligation implies well-foundedness, the
   induction principle, the no-infinite-chain formulation, and the
   transfer of a discharge to any extracted graph included in the source
   graph (locale decreases_pipeline).
   What is assumed: nothing beyond the definitions; the representative
   instance restricts attention to structural-size measures (lexicographic
   and accumulated-state measures named by real decreases clauses are
   outside this artifact).
   What is excluded: the compiler's obligation generator and its report;
   the TIR-level call-graph extraction; partial correctness of the
   functions themselves (this theory is about termination only).
   What is proven here: the well-foundedness bridge, the induction
   principle, the no-infinite-chain formulation, the representative
   structural instance, and the discharge-transfer lemmas.
   What remains unknown: the bridge from the verifier's `discharged` report
   to the recursion graph of the contracted function
   (verifier_report_soundness, behind the missing lemma
   report_soundness_bridge); until it is discharged the decreases clause
   contributes no evidence class beyond E2.
   ========================================================================= *)

section {* The obligation shape *}

type_synonym 'a call_graph = "('a × 'a) set"
  (* Edges (caller, callee): one edge per direct recursive call site. *)

definition measure_decreases :: "('a ⇒ nat) ⇒ 'a call_graph ⇒ bool" where
  "measure_decreases m calls ⟷
    (∀caller callee. (caller, callee) ∈ calls ⟶ m callee < m caller)"
  (* The obligation a `decreases` clause puts on a contracted function: for
     the measure named by the clause, every direct recursive call strictly
     decreases it. Discharge = this conjunction over the call graph the
     verifier extracts. *)

definition obligation_rel :: "'a call_graph ⇒ ('a × 'a) set" where
  "obligation_rel calls = prod.swap ` calls"
  (* The relation the licensed induction runs on: the swapped edges, so the
     callee is the smaller side. *)

lemma obligation_rel_edge:
  assumes "(caller, callee) ∈ calls"
  shows "(callee, caller) ∈ obligation_rel calls"
  using assms by (simp add: obligation_rel_def)

section {* What a discharge licenses *}

theorem discharged_obligation_is_wf:
  assumes dec: "measure_decreases m calls"
  shows "wf (obligation_rel calls)"
proof -
  have wf_img: "wf (inv_image less_than m)"
    by (rule wf_inv_image) (rule wf_less_than)
  have sub: "obligation_rel calls ⊆ inv_image less_than m"
  proof
    fix p
    assume p: "p ∈ obligation_rel calls"
    then obtain caller callee
      where pc: "p = (callee, caller)" and edge: "(caller, callee) ∈ calls"
      by (auto simp: obligation_rel_def)
    from dec edge have "m callee < m caller" by (simp add: measure_decreases_def)
    with pc show "p ∈ inv_image less_than m" by (simp add: inv_image_def)
  qed
  from wf_subset[OF wf_img sub] show ?thesis .
qed

theorem decreases_induction:
  assumes wf_rel: "wf (obligation_rel calls)"
    and step: "⋀x. ∀y. (x, y) ∈ calls ⟶ P y ⟹ P x"
  shows "P x"
proof -
  have "∀x. (∀y. (y, x) ∈ obligation_rel calls ⟶ P y) ⟶ P x"
  proof
    fix x
    assume hyp: "∀y. (y, x) ∈ obligation_rel calls ⟶ P y"
    have "∀y. (x, y) ∈ calls ⟶ P y"
    proof
      fix y
      assume edge: "(x, y) ∈ calls"
      have "(y, x) ∈ obligation_rel calls" using edge by (rule obligation_rel_edge)
      with hyp have "P y" by blast
      then show "P y" .
    qed
    then show "P x" using step by blast
  qed
  from wf_induct[OF wf_rel this] show ?thesis .
qed

theorem no_infinite_call_chains:
  assumes dec: "measure_decreases m calls"
  shows "¬ (∃s :: nat ⇒ 'a. ∀n. (s n, s (Suc n)) ∈ calls)"
proof
  assume chain: "∃s. ∀n. (s n, s (Suc n)) ∈ calls"
  then obtain s where s: "∀n. (s n, s (Suc n)) ∈ calls" by blast
  from dec have wfr: "wf (obligation_rel calls)"
    by (rule discharged_obligation_is_wf)
  hence nochain: "¬ (∃f :: nat ⇒ 'a. ∀i. (f (Suc i), f i) ∈ obligation_rel calls)"
    by (simp add: wf_iff_no_infinite_down_chain)
  have "∀i. (s (Suc i), s i) ∈ obligation_rel calls"
  proof
    fix i
    from s have "(s i, s (Suc i)) ∈ calls" by blast
    then show "(s (Suc i), s i) ∈ obligation_rel calls" by (rule obligation_rel_edge)
  qed
  with nochain show False by blast
qed

section {* A representative instance: structural size on terms *}

datatype sterm = SVar nat | SApp sterm sterm | SLam nat sterm

primrec sterm_size :: "sterm ⇒ nat" where
  "sterm_size (SVar v) = 1" |
  "sterm_size (SApp a b) = 1 + sterm_size a + sterm_size b" |
  "sterm_size (SLam v b) = 1 + sterm_size b"

primrec is_subterm :: "sterm ⇒ sterm ⇒ bool" where
  "is_subterm s (SVar v) = False" |
  "is_subterm s (SApp a b) = (s = a ∨ s = b ∨ is_subterm s a ∨ is_subterm s b)" |
  "is_subterm s (SLam v b) = (s = b ∨ is_subterm s b)"

lemma subterm_size_decrease:
  assumes "is_subterm s t"
  shows "sterm_size s < sterm_size t"
  using assms by (induct t) auto

primrec subterm_edges :: "sterm ⇒ (sterm × sterm) set" where
  "subterm_edges (SVar v) = {}" |
  "subterm_edges (SApp a b) =
    {(SApp a b, a), (SApp a b, b)} ∪ subterm_edges a ∪ subterm_edges b" |
  "subterm_edges (SLam v b) = {(SLam v b, b)} ∪ subterm_edges b"

theorem subterm_obligation_discharged:
  shows "measure_decreases sterm_size (subterm_edges t)"
  by (induct t) (auto simp: measure_decreases_def)

corollary subterm_obligation_is_wf:
  shows "wf (obligation_rel (subterm_edges t))"
  by (rule discharged_obligation_is_wf) (rule subterm_obligation_discharged)

section {* Discharge transfer to the extracted graph *}

locale decreases_pipeline =
  fixes extracted :: "'a call_graph"
    and source :: "'a call_graph"
    and m :: "'a ⇒ nat"
  assumes fidelity: "extracted ⊆ source"
begin

theorem discharge_transfers:
  assumes dec: "measure_decreases m source"
  shows "measure_decreases m extracted"
  using fidelity dec by (auto simp: measure_decreases_def)

theorem extracted_obligation_is_wf:
  assumes dec: "measure_decreases m source"
  shows "wf (obligation_rel extracted)"
  using discharge_transfers[OF dec] by (rule discharged_obligation_is_wf)

end

section {* What this artifact does not establish *}

datatype report_result = discharged | unproven | translation_failure

theorem verifier_report_soundness:
  fixes report :: "'f ⇒ report_result"
    and recursion :: "'f ⇒ 'a call_graph"
    and m :: "'a ⇒ nat"
    and f :: "'f"
  assumes "report f = discharged"
  shows "measure_decreases m (recursion f)"
  (* The compiler-side claim: a function the verifier reports as discharged
     has a call graph on which the measure named by its decreases clause
     strictly decreases per call. *)
  (* Modeling the obligation generator and its report (verify_build.cpp,
     Profile B and C) is outside this artifact, so the bridge is stated
     here and discharged nowhere. Until it is discharged, the decreases
     clause contributes no evidence class beyond E2. *)
  (* missing lemma: report_soundness_bridge -- discharged report implies the measure decreases on the recursion graph *)
  sorry

end
