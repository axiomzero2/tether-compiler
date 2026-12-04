theory TetherInterner
  imports Main
begin

(* =========================================================================
   TetherInterner -- the chained interner as a table model over byte lists.

   Property (harness property P3, CEP-SMT-01): for any sequence of intern
   operations,

     (1) no false negative: a key that has been stored (its intern returned
         an id) is always found again while it is present. The interner has
         no removal operation, so presence is monotone; the capacity
         failure mode returns the invalid-id sentinel, never a wrong id.
     (2) uniqueness: distinct keys map to distinct ids, and re-interning a
         key returns the id it was first given.

   Mirrored source:
     hot/lexer/interner.cpp   fnv1a_hash, Interner::intern, Interner::view
                              (kFnvOffsetBasis 14695981039346656037,
                              kFnvPrime 1099511628211; ids 1-based;
                              k_invalid_id 0xFFFFFFFF; exhausted_ flag)

   Status: formalization artifact. NOT EXECUTED in this environment;
   Isabelle/HOL is not installed here. Independent checking requires
   `isabelle build -D verification/hol` (session ROOT in this directory).
   Every unfinished proof carries an explicit `sorry` preceded by a comment
   naming the missing lemma.

   Model: keys are byte lists (naturals below 256 in the concrete
   semantics). FNV-1a is a left fold (the C loop is the same recurl shape)
   with the uint64 wrap made explicit as a final mod per step. The bucket
   of a key is hash mod 2^k for k bucket bits (the C's
   hash AND (bucket_count - 1) is the mask form of the same residue for
   power-of-two bucket counts). The table is a record of entries and
   capacity; interning prepends a fresh entry with the next 1-based id, so
   the model's single entry list stands in for the C's per-bucket
   next-pointer chains, restricted to one bucket by the entry_matches
   predicate. Scan order within a chain does not affect the result because
   the table never holds two entries with equal bytes; that invariant is
   stated as distinct_entry_ids and is one of the open lemmas.

   Hash injectivity is NOT assumed anywhere in this theory. FNV-1a
   collisions place distinct keys in one bucket; the chain walk handles
   them by comparing full byte sequences, which entry_matches mirrors.

   What is claimed: the two properties above, for every operation list, by
   induction on the operations.
   What is assumed: the interner was reserved before use (the model starts
   from a reserved table); k is fixed per session.
   What is excluded: reserve and its failure paths; the empty-key case
   (the C returns the reserved id 0 for an empty view before any table
   work); the k_max_string_bytes (4096) and k_max_interner_entries (65536)
   guards, which the capacity parameter of the model covers abstractly;
   the view round-trip.
   What is proven here: the step-level lemmas (a hit is a no-op that
   returns the stored id; a miss with room extends the table head-on; the
   fresh key is found after its insert; lookups of other keys are stable).
   What remains unknown: the run-level no-false-negative and uniqueness
   inductions, the mask/mod equivalence, and the find-extraction lemma,
   each behind a named missing lemma.
   ========================================================================= *)

section {* FNV-1a over a byte list *}

definition fnv_offset_basis :: nat where
  "fnv_offset_basis = 14695981039346656037"

definition fnv_prime :: nat where
  "fnv_prime = 1099511628211"

definition word64_mod :: nat where
  "word64_mod = 2 ^ 64"

definition fnv_step :: "nat ⇒ nat ⇒ nat" where
  "fnv_step h b = ((h XOR b) * fnv_prime) mod word64_mod"
  (* Mirrors fnv1a_hash of hot/lexer/interner.cpp: hash ^= byte;
     hash *= kFnvPrime; the uint64 wrap is the final mod, applied per step
     so the model stays in the same residue ring as the C at every point. *)

definition fnv1a :: "nat list ⇒ nat" where
  "fnv1a bytes = foldl fnv_step fnv_offset_basis bytes"
  (* The C loop is a left fold over the bytes (recurl); foldl is the same
     shape and the model's single recursion form. *)

section {* Buckets *}

definition bucket_of :: "nat ⇒ nat ⇒ nat" where
  "bucket_of k hash = hash mod (2 ^ k)"
  (* k is the base-two logarithm of the bucket count; the C selects the
     bucket with hash AND (bucket_count - 1). *)

lemma mask_mod_equivalence:
  assumes "0 < k"
  shows "hash AND (2 ^ k - 1) = hash mod (2 ^ k)"
  (* Masking the low k bits equals the residue modulo 2^k; the proof needs
     the nat bitwise decomposition of AND. *)
  (* missing lemma: mask_mod_equivalence -- hash AND (2^k - 1) = hash mod 2^k *)
  sorry

section {* The table model *}

record entry =
  entry_id :: nat
  entry_bytes :: "nat list"

record table =
  table_entries :: "entry list"
  table_capacity :: nat

definition entry_matches :: "nat ⇒ nat list ⇒ entry ⇒ bool" where
  "entry_matches k key e ⟷
    entry_bytes e = key ∧
    bucket_of k (fnv1a (entry_bytes e)) = bucket_of k (fnv1a key)"
  (* The chain walk: the C visits the entries of one bucket and compares
     the full byte sequence and its length; entry_matches is that
     comparison. The bucket conjunct mirrors the restriction to one
     bucket's chain; for equal bytes it is trivially satisfied because
     fnv1a is deterministic. *)

definition interner_lookup :: "nat ⇒ table ⇒ nat list ⇒ nat option" where
  "interner_lookup k t key =
    (case find (entry_matches k key) (table_entries t) of
       Some e ⇒ Some (entry_id e) |
       None ⇒ None)"
  (* Model of the intern lookup path. Abstraction note: the C walks the
     per-bucket chain head-first; the model scans one entry list filtered
     by entry_matches. The two agree on the returned id because the table
     never holds two entries with equal bytes (distinct_entry_ids). *)

definition intern :: "nat ⇒ nat ⇒ table ⇒ nat list ⇒ (table × nat option)" where
  "intern k capacity t key =
    (case interner_lookup k t key of
       Some id ⇒ (t, Some id) |
       None ⇒
         if capacity ≤ length (table_entries t) then (t, None)
         else (t⟨table_entries :=
                ⟨entry_id = length (table_entries t) + 1, entry_bytes = key⟩ #
                   table_entries t⟩,
               Some (length (table_entries t) + 1)))"
  (* Mirrors Interner::intern: a hit returns the stored id; a miss with
     room stores a fresh entry with the next 1-based id; a miss without
     room fails. None corresponds to the C's k_invalid_id (0xFFFFFFFF)
     together with exhausted_ set to true. *)

section {* Step-level lemmas *}

lemma intern_hit_is_noop:
  assumes "interner_lookup k t key = Some id"
  shows "fst (intern k capacity t key) = t ∧
         snd (intern k capacity t key) = Some id"
  using assms by (simp add: intern_def split: option.splits)

lemma intern_miss_extends:
  assumes "interner_lookup k t key = None"
    and "length (table_entries t) < capacity"
  shows "table_entries (fst (intern k capacity t key))
       = ⟨entry_id = length (table_entries t) + 1, entry_bytes = key⟩ #
           table_entries t ∧
         snd (intern k capacity t key) = Some (length (table_entries t) + 1)"
  using assms by (simp add: intern_def split: option.splits)

lemma interner_lookup_finds_fresh_insert:
  assumes "interner_lookup k t key = None"
    and "length (table_entries t) < capacity"
  shows "interner_lookup k (fst (intern k capacity t key)) key
       = Some (length (table_entries t) + 1)"
  using assms by (simp add: intern_def interner_lookup_def entry_matches_def
                            split: option.splits)

lemma interner_lookup_stable_under_intern:
  assumes "key' ≠ key"
  shows "interner_lookup k (fst (intern k capacity t key)) key'
       = interner_lookup k t key'"
  using assms by (simp add: intern_def interner_lookup_def entry_matches_def
                            split: option.splits)

lemma interner_lookup_compares_bytes:
  assumes "interner_lookup k t key = Some id"
  shows "∃e. e ∈ set (table_entries t) ∧ entry_id e = id ∧ entry_bytes e = key"
  (* A hit is grounded in a full byte comparison: whatever the bucket
     assignment, the returned id belongs to an entry whose bytes equal the
     key. *)
  (* The List library states this extraction; the assembly is not written
     out in this artifact. *)
  (* missing lemma: find_Some_extract -- find P xs = Some x yields P x and x in set xs *)
  sorry

section {* The operation walk *}

fun interner_run :: "nat ⇒ nat ⇒ table ⇒ nat list ⇒ (table × nat option list)" where
  "interner_run k capacity t [] = (t, [])" |
  "interner_run k capacity t (key # keys) =
    (let (t', res) = intern k capacity t key
     in (fst (interner_run k capacity t' keys),
         res # snd (interner_run k capacity t' keys)))"

section {* The two properties *}

theorem no_false_negative:
  fixes key :: "nat list" and i :: nat and id :: nat
  assumes len: "i < length keys"
    and key_i: "keys ! i = key"
    and res: "snd (interner_run k capacity t0 keys) ! i = Some id"
  shows "interner_lookup k (fst (interner_run k capacity t0 keys)) key = Some id"
  (* A stored key is always found while present: the interner has no
     removal operation, so presence is monotone, and once intern has
     returned Some id for key, every later intern of key hits
     (intern_hit_is_noop) and every lookup finds it. Induction on keys
     threads the table state through the run. *)
  (* Combined with interner_lookup_finds_fresh_insert and
     interner_lookup_stable_under_intern, threading the table state carries
     the hit to the final table. *)
  (* missing lemma: run_table_threading -- table entering position i is fst (interner_run k capacity t0 (take i keys)) *)
  sorry

theorem table_ids_injective_on_bytes:
  assumes e1: "e1 ∈ set (table_entries t)"
    and e2: "e2 ∈ set (table_entries t)"
    and neq: "entry_bytes e1 ≠ entry_bytes e2"
  shows "entry_id e1 ≠ entry_id e2"
  (* Distinct keys map to distinct ids: every insert assigns the fresh id
     length + 1 and never reuses one, and a key that is already present
     never inserts again (intern_hit_is_noop). *)
  (* Along any table reachable by intern the entry ids are pairwise
     distinct and the entry bytes are pairwise distinct; induction on the
     insert list. *)
  (* missing lemma: distinct_entry_ids -- ids and bytes pairwise distinct along reachable tables *)
  sorry

theorem distinct_keys_distinct_ids:
  fixes i j :: nat and id_i id_j :: nat
  assumes len_i: "i < length keys"
    and len_j: "j < length keys"
    and neq: "keys ! i ≠ keys ! j"
    and res_i: "snd (interner_run k capacity t0 keys) ! i = Some id_i"
    and res_j: "snd (interner_run k capacity t0 keys) ! j = Some id_j"
  shows "id_i ≠ id_j"
  (* The run-level uniqueness statement. What it does NOT assume: the hash
     is not injective. Distinct keys may share a bucket, and the chain
     walk's full byte comparison -- entry_matches -- is what keeps their
     ids apart. *)
  (* missing lemma: distinct_entry_ids (stated above, still open) and run_table_threading *)
  sorry

end
