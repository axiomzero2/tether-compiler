
; --- query 12: compiler mul u64 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_u64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((p (bvmul ((_ zero_extend 64) a) ((_ zero_extend 64) b)))) (not (= p ((_ zero_extend 64) ((_ extract 63 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (bvuge (bvmul ((_ zero_extend 64) a) ((_ zero_extend 64) b)) (_ bv18446744073709551616 128)))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_mul_u64 a b) (canonical_ovf a b)))
(check-sat)