
(reset)
(set-logic ALL)

; --- query 07: compiler sub u32 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (bvult a b)))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvult ((_ zero_extend 32) a) ((_ zero_extend 32) b)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_sub_u32 a b) (canonical_ovf a b)))
(check-sat)