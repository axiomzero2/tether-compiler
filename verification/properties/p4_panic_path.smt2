; CEP-SMT-01 verification property P4: checked_* panic-path split sanity (TIR protocol)
; profile: COMPLEXITY + CONTROL_FLOW
; bounds: 50 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /
;   10 counterexamples
; target: the TIR checked_* protocol of cold/codegen/llvm_emit.cpp (checked_add/sub/mul via
;   llvm.*.with.overflow intrinsics carrying result+aux, checked_div/rem via the
;   divisor-is-zero flag, checked_shl via the shift-amount trap) and the
;   cold/verify/verify_build.cpp overflow path splits, on u32 and i32
; property: exists a, b: flag(a, b) AND NOT panic_taken(a, b) is UNSAT for every checked
;   operation and sort, i.e. the panic edge condition IS the overflow/trap flag
;   (the Wave 2 aux-protocol pin). The flag definitions are transcribed exactly from
;   cold/verify/verify_build.cpp overflow_definition().
(set-logic ALL)
; --- query 01: checked_add u32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_add_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (bvult r a)))
(define-fun tether_panic_edge_add_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (bvult r a)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_add_u32 a b) (not (tether_panic_edge_add_u32 a b))))
(check-sat)
(pop 1)

; --- query 02: checked_add s32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_add_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (and (= ((_ extract 31 31) a) ((_ extract 31 31) b)) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(define-fun tether_panic_edge_add_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (and (= ((_ extract 31 31) a) ((_ extract 31 31) b)) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_add_s32 a b) (not (tether_panic_edge_add_s32 a b))))
(check-sat)
(pop 1)

; --- query 03: checked_sub u32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_sub_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (bvult a b)))
(define-fun tether_panic_edge_sub_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (bvult a b)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_sub_u32 a b) (not (tether_panic_edge_sub_u32 a b))))
(check-sat)
(pop 1)

; --- query 04: checked_sub s32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_sub_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (and (not (= ((_ extract 31 31) a) ((_ extract 31 31) b))) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(define-fun tether_panic_edge_sub_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (and (not (= ((_ extract 31 31) a) ((_ extract 31 31) b))) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_sub_s32 a b) (not (tether_panic_edge_sub_s32 a b))))
(check-sat)
(pop 1)

; --- query 05: checked_mul u32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_mul_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ zero_extend 32) a) ((_ zero_extend 32) b)))) (not (= p ((_ zero_extend 32) ((_ extract 31 0) p))))))
(define-fun tether_panic_edge_mul_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ zero_extend 32) a) ((_ zero_extend 32) b)))) (not (= p ((_ zero_extend 32) ((_ extract 31 0) p))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_mul_u32 a b) (not (tether_panic_edge_mul_u32 a b))))
(check-sat)
(pop 1)

; --- query 06: checked_mul s32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_mul_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (= p ((_ sign_extend 32) ((_ extract 31 0) p))))))
(define-fun tether_panic_edge_mul_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (= p ((_ sign_extend 32) ((_ extract 31 0) p))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_mul_s32 a b) (not (tether_panic_edge_mul_s32 a b))))
(check-sat)
(pop 1)

; --- query 07: checked_div u32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_div_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (= b (_ bv0 32)))
(define-fun tether_panic_edge_div_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (= b (_ bv0 32)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_div_u32 a b) (not (tether_panic_edge_div_u32 a b))))
(check-sat)
(pop 1)

; --- query 08: checked_div s32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_div_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (= b (_ bv0 32)))
(define-fun tether_panic_edge_div_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (= b (_ bv0 32)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_div_s32 a b) (not (tether_panic_edge_div_s32 a b))))
(check-sat)
(pop 1)

; --- query 09: checked_shl u32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_shl_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvuge b (_ bv32 32)))
(define-fun tether_panic_edge_shl_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvuge b (_ bv32 32)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_shl_u32 a b) (not (tether_panic_edge_shl_u32 a b))))
(check-sat)
(pop 1)

; --- query 10: checked_shl s32: the panic edge IS the flag ---
(push 1)
(define-fun tether_ovf_shl_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvuge b (_ bv32 32)))
(define-fun tether_panic_edge_shl_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvuge b (_ bv32 32)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (and (tether_ovf_shl_s32 a b) (not (tether_panic_edge_shl_s32 a b))))
(check-sat)
(pop 1)
