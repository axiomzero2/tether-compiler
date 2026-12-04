theory TetherArena
  imports Main
begin

(* =========================================================================
   TetherArena -- the BumpArena bump allocator as an inductive
   list-of-allocations model.

   Property (harness property P2, CEP-SMT-01): for a walk over a list of
   (size, alignment) requests against a fixed capacity,

     (1) bounds: every frame lies within [base, base + capacity). In the
         offset model this is offset + size <= capacity; offsets are
         nonnegative by construction, so the lower side is automatic.
     (2) ownership: the frames are pairwise disjoint -- no byte of the
         arena belongs to two frames.
     (3) transactionality: a failed allocation leaves the allocator state
         unchanged; the used cursor does not move.

   Mirrored source:
     include/tether/core/arena.hpp   BumpArena::allocate, k_max_alignment

   Status: formalization artifact. NOT EXECUTED in this environment;
   Isabelle/HOL is not installed here. Independent checking requires
   `isabelle build -D verification/hol` (session ROOT in this directory).
   Every unfinished proof carries an explicit `sorry` preceded by a comment
   naming the missing lemma.

   Model: the allocator state is the used cursor (a natural byte offset
   from the base). One allocation step either fails -- returns None and
   leaves the cursor unchanged -- or succeeds, returning the aligned offset
   and advancing the cursor by padding + size. The walk over a request list
   is the fold of that step; the frames are the successful pairs of offset
   and request. align_up is the C mask expression
   (cursor + a - 1) AND NOT (a - 1) formalized over naturals.

   What is claimed: the three properties above, for every request list and
   every capacity, by induction on the allocation list.
   What is assumed: the used-cursor invariant used <= capacity (the C
   maintains it by construction); the base pointer is aligned to every
   requested alignment, so the C's alignment arithmetic on absolute
   addresses coincides with arithmetic on offsets (the documented
   environmental contract of reserve).
   What is excluded: the null-base case (a degenerate capacity-zero arena
   where every allocation fails) and pointer reconstruction; the CEP
   make() wrappers; the reserve-time table allocations of the interner.
   What is proven here: the step-level lemmas (failure inertness, the
   capacity bound, success bounds) and the used-cursor bound over the whole
   walk.
   What remains unknown: the frame-bounds, disjointness, and prefix
   transactionality inductions, each behind a named missing lemma.
   ========================================================================= *)

section {* The align-up function over naturals *}

definition k_max_alignment :: nat where
  "k_max_alignment = 64"

definition align_up :: "nat ⇒ nat ⇒ nat" where
  "align_up cursor a = (cursor + a - 1) AND (NOT (a - 1))"
  (* Mirrors (current + (alignment - 1)) & ~(uintptr)alignment - 1 of
     BumpArena::allocate over naturals; cursor is the byte offset of the
     allocation cursor from the arena base. The definition requires a >= 1;
     a = 0 is rejected by alloc_step before align_up is reached. The
     AND-NOT form is the C semantics for every accepted alignment; the
     equivalent division form for power-of-two alignments is stated as
     align_up_mask_equivalence and is what the proof sketches use. *)

lemma align_up_mask_equivalence:
  assumes "a = 2 ^ k"
  shows "align_up cursor a = a * ((cursor + a - 1) div a)"
  (* Clearing the low log2(a) bits of cursor + a - 1 equals rounding up to
     the next multiple of a; the proof needs the nat bitwise decomposition
     of AND NOT against a power-of-two mask. *)
  (* missing lemma: align_up_mask_equivalence -- AND NOT mask equals a * ceil(cursor / a) for a = 2^k *)
  sorry

lemma align_up_monotone:
  assumes "0 < a"
  shows "cursor ≤ align_up cursor a"
  (* Clearing low bits of cursor + a - 1 removes at most a - 1, so the
     result stays at or above cursor; on power-of-two alignments it follows
     from align_up_mask_equivalence. *)
  (* missing lemma: align_up_monotone -- 0 < a implies cursor <= align_up cursor a *)
  sorry

section {* One allocation step *}

type_synonym request = "nat × nat"
  (* (size, alignment), mirroring allocate(size, alignment) *)

definition alloc_step :: "nat ⇒ nat ⇒ request ⇒ (nat option × nat)" where
  "alloc_step capacity used r =
    (let size = fst r; a = snd r in
     if a = 0 ∨ k_max_alignment < a then (None, used)
     else let aligned = align_up used a in
          if capacity < aligned + size then (None, used)
          else (Some aligned, aligned + size))"
  (* Mirrors the guards of BumpArena::allocate: zero alignment, alignment
     above k_max_alignment, and the padding/size capacity test. The C test
     `padding > capacity - used || size > capacity - used - padding`
     equals `capacity < aligned + size`, because padding = aligned - used
     and the C performs no unsigned underflow before the test. Excluded
     from the model: the null-base guard (the degenerate case in which
     every allocation fails) and pointer reconstruction; the model tracks
     offsets in [0, capacity) under the alignment assumption stated in the
     header. *)

lemma alloc_step_failure_inert:
  assumes "fst (alloc_step capacity used r) = None"
  shows "snd (alloc_step capacity used r) = used"
  using assms by (cases r) (simp add: alloc_step_def split: if_splits)

lemma alloc_step_used_bound:
  assumes "used ≤ capacity"
  shows "snd (alloc_step capacity used r) ≤ capacity"
  using assms by (cases r) (simp add: alloc_step_def split: if_splits)

lemma alloc_step_success_bounds:
  assumes "fst (alloc_step capacity used r) = Some off"
  shows "off + snd r ≤ capacity ∧ snd (alloc_step capacity used r) = off + snd r"
  using assms by (cases r) (simp add: alloc_step_def split: if_splits)

lemma alloc_step_success_monotone:
  assumes "fst (alloc_step capacity used r) = Some off"
  shows "used ≤ off"
  (* The Some branch returns align_up used a, which is at least used. *)
  (* missing lemma: align_up_monotone (stated above, still open) *)
  sorry

section {* The allocation walk *}

fun arena_run :: "nat ⇒ nat ⇒ request list ⇒ (nat × nat option list)" where
  "arena_run capacity used [] = (used, [])" |
  "arena_run capacity used (r # rs) =
    (let (res, used') = alloc_step capacity used r
     in (fst (arena_run capacity used' rs), res # snd (arena_run capacity used' rs)))"

lemma arena_run_failure_transparent:
  assumes "fst (alloc_step capacity used r) = None"
  shows "arena_run capacity used (r # rs)
       = (fst (arena_run capacity used rs), None # snd (arena_run capacity used rs))"
  using assms by (simp add: alloc_step_def split: if_splits)

theorem arena_run_used_bound:
  assumes le: "used ≤ capacity"
  shows "fst (arena_run capacity used rs) ≤ capacity"
  using le
proof (induct rs arbitrary: used)
  case Nil
  then show ?case by simp
next
  case (Cons r rs)
  have stepped: "snd (alloc_step capacity used r) ≤ capacity"
    using Cons.prems alloc_step_used_bound by blast
  have rec: "fst (arena_run capacity (snd (alloc_step capacity used r)) rs) ≤ capacity"
    using Cons.hyps stepped by blast
  then show ?case by simp
qed

section {* Frames and the three properties *}

fun frame_list :: "request list ⇒ nat option list ⇒ ((nat × request) list)" where
  "frame_list [] _ = []" |
  "frame_list (r # rs) (None # outs) = frame_list rs outs" |
  "frame_list (r # rs) (Some off # outs) = (off, r) # frame_list rs outs" |
  "frame_list _ _ = []"

theorem frame_bounds:
  assumes le: "used ≤ capacity"
  shows "∀(off, r) ∈ set (frame_list rs (snd (arena_run capacity used rs))).
           off + snd r ≤ capacity"
  (* Induction on rs, threading the used bound; the Cons case combines
     alloc_step_success_bounds for the head's frame, if any, with the
     recursive call on the remaining outputs. Every frame [off, off + size)
     then lies within [base, base + capacity): offsets are nonnegative, so
     off + size <= capacity is exactly the containment. *)
  (* The frame list of a walk is the head's frame, if any, prepended to the
     recursive frame list; it decomposes through alloc_step exactly as
     arena_run does. *)
  (* missing lemma: frame_list_step_case -- frame_list (r # rs) outs decomposes through alloc_step *)
  sorry

definition frames_disjoint :: "((nat × request) list) ⇒ bool" where
  "frames_disjoint fs ⟷
    (∀i j. i < length fs ∧ j < length fs ∧ i ≠ j ⟶
      (let f1 = fs ! i; f2 = fs ! j in
         fst f1 + snd (snd f1) ≤ fst f2 ∨
         fst f2 + snd (snd f2) ≤ fst f1))"
  (* Pairwise disjointness of the half-open frames [offset, offset + size):
     two frames are disjoint when one ends at or before the other starts.
     This is the ownership property: no byte of the arena belongs to two
     frames. *)

theorem frames_pairwise_disjoint:
  assumes le: "used ≤ capacity"
  shows "frames_disjoint (frame_list rs (snd (arena_run capacity used rs)))"
  (* Induction on rs; the Cons case needs the new frame to sit at or after
     the previous cursor and at or before every later frame's offset,
     because align_up only moves the cursor forward and later frames start
     at or after the updated cursor. *)
  (* The offsets emitted along a walk are nondecreasing and each successful
     frame ends at or before the next successful frame's offset; the proof
     rests on align_up_monotone and alloc_step_success_monotone. *)
  (* missing lemma: frame_chain_monotonicity -- emitted offsets nondecreasing, frames ordered by end <= next offset *)
  sorry

theorem failed_request_inert_in_run:
  assumes "fst (alloc_step capacity u r) = None"
  shows "fst (arena_run capacity u (rs1 @ r # rs2))
       = fst (arena_run capacity u (rs1 @ rs2))"
  (* Transactionality at the walk level: a failed request does not move the
     cursor, so the used value after the run is the one the run without
     that request produces. Induction on rs1 threads the used value into
     the segment after the prefix; the base case is
     arena_run_failure_transparent. *)
  (* The walk over a concatenation feeds the first segment's final used
     value into the second segment. *)
  (* missing lemma: used_threading_through_prefix -- used entering the segment after rs1 is fst (arena_run capacity u rs1) *)
  sorry

end
