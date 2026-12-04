
(reset)
(set-logic ALL)

; --- query 02: compiler add s64 vs canonical mathematical definition ---
(define-fun tether_ovf_add_s64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvadd a b))) (and (= ((_ extract 63 63) a) ((_ extract 63 63) b)) (not (= ((_ extract 63 63) a) ((_ extract 63 63) r))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((sum (bvadd ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (and (bvsle (_ bv340282366920938463454151235394913435648 128) sum) (bvsle sum (_ bv9223372036854775807 128))))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_add_s64 a b) (canonical_ovf a b)))
(check-sat)