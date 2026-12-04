
(reset)
(set-logic ALL)

; --- query 04: compiler add u64 vs canonical mathematical definition ---
(define-fun tether_ovf_add_u64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvadd a b))) (bvult r a)))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((sum (bvadd ((_ zero_extend 64) a) ((_ zero_extend 64) b)))) (not (= ((_ extract 127 64) sum) (_ bv0 64)))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_add_u64 a b) (canonical_ovf a b)))
(check-sat)