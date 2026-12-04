
; --- query 08: compiler sub u64 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_u64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvsub a b))) (bvult a b)))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (bvult ((_ zero_extend 64) a) ((_ zero_extend 64) b)))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_sub_u64 a b) (canonical_ovf a b)))
(check-sat)