; tether obligation tether.obl.divide.ensures.1 path 1
; property: ensures holds on this return path
; profile: B/C bounded generation (CEP-SMT-01)
; bounds: 50 steps, 50 path conditions, loops bounded out
(set-logic ALL)
(define-fun tether_ovf_div_s64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (= b (_ bv0 64)))
(declare-fun p_denominator () (_ BitVec 64))
(declare-fun p_numerator () (_ BitVec 64))
(assert (not (= p_denominator (_ bv0 64))))
(assert (not (tether_ovf_div_s64 p_numerator p_denominator)))
(assert (not (= (bvsdiv p_numerator p_denominator) (bvsdiv p_numerator p_denominator))))
(check-sat)
