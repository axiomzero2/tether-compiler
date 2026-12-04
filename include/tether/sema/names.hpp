// CEP:FILE: include/tether/sema/names.hpp
// CEP:WHAT: Canonical identifier vocabulary of compiler-known names, reserved spellings, effect-mask layout, and node field encodings used by semantic analysis.
// CEP:WHY: Sema must recognize builtins, conversion methods, and reserved constructs deterministically by identifier id alone; the pipeline seeds the shared interner with this vocabulary in declaration order before lexing so ids below kFirstUserNameId are compiler-reserved (TTH-002-OQ-009, TTH-007-OQ-001, TTH-015-OQ-023 through OQ-027).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; compile-time constants and single-expression helpers only.
// CEP:ASSUMES: the driver seeds the shared interner with these spellings in this order; user identifiers intern at ids of kFirstUserNameId and above.
// CEP:COST: compile-time constants only; helpers are single-expression constexpr.
// CEP:EVIDENCE: unit tests construct ASTs with exactly these ids and assert the corresponding diagnostics.

#pragma once

#include <cstdint>

#include "tether/lexer/token.hpp"
#include "tether/sema/types.hpp"

namespace tether::sema::builtin {

// Primitive and builtin type spellings, in interner seeding order.
inline constexpr std::uint32_t kTypeU8 = 1U;
inline constexpr std::uint32_t kTypeU16 = 2U;
inline constexpr std::uint32_t kTypeU32 = 3U;
inline constexpr std::uint32_t kTypeU64 = 4U;
inline constexpr std::uint32_t kTypeUsize = 5U;
inline constexpr std::uint32_t kTypeI8 = 6U;
inline constexpr std::uint32_t kTypeI16 = 7U;
inline constexpr std::uint32_t kTypeI32 = 8U;
inline constexpr std::uint32_t kTypeI64 = 9U;
inline constexpr std::uint32_t kTypeIsize = 10U;
inline constexpr std::uint32_t kTypeF32 = 11U;
inline constexpr std::uint32_t kTypeF64 = 12U;
inline constexpr std::uint32_t kTypeBool = 13U;
inline constexpr std::uint32_t kTypeChar = 14U;
inline constexpr std::uint32_t kTypeRawPtr = 15U;
inline constexpr std::uint32_t kTypeSelf = 16U;
inline constexpr std::uint32_t kValueSelf = 17U;

// The postcondition name of an ensures clause (TTH-006 section 4.3); the
// parser seeds the spelling so contract payloads resolve by builtin id.
inline constexpr std::uint32_t kValueResult = 18U;

// Intrinsic value forms recognized in call position.
inline constexpr std::uint32_t kFnDrop = 20U;
inline constexpr std::uint32_t kFnCopy = 21U;
inline constexpr std::uint32_t kFnMove = 22U;
inline constexpr std::uint32_t kFnBorrow = 23U;
inline constexpr std::uint32_t kFnBorrowMut = 24U;
inline constexpr std::uint32_t kFnEndBorrow = 25U;
inline constexpr std::uint32_t kFnReborrow = 26U;
inline constexpr std::uint32_t kFnReborrowMut = 27U;
inline constexpr std::uint32_t kFnPanic = 28U;
inline constexpr std::uint32_t kFnAbort = 29U;
inline constexpr std::uint32_t kFnSizeOf = 30U;
inline constexpr std::uint32_t kFnAlignOf = 31U;
inline constexpr std::uint32_t kFnExposeAddr = 32U;
inline constexpr std::uint32_t kFnFromExposedAddr = 33U;
inline constexpr std::uint32_t kFnRawPtr = 34U;
inline constexpr std::uint32_t kFnAsSlice = 35U;
inline constexpr std::uint32_t kFnAsFnPtr = 36U;
inline constexpr std::uint32_t kFnDynamicRef = 37U;

// Explicit conversion method names (TTH-015-OQ-024 through OQ-027).
inline constexpr std::uint32_t kMethodFrom = 40U;
inline constexpr std::uint32_t kMethodTryFrom = 41U;
inline constexpr std::uint32_t kMethodTruncInto = 42U;
inline constexpr std::uint32_t kMethodWrapInto = 43U;
inline constexpr std::uint32_t kMethodSaturateInto = 44U;
inline constexpr std::uint32_t kMethodRoundInto = 45U;

// Checked-arith method encoding: id = kArithMethodBase + prefix * 8 + operation.
inline constexpr std::uint32_t kArithMethodBase = 64U;
inline constexpr std::uint32_t kArithMethodSpan = 32U;
inline constexpr std::uint32_t kArithPrefixWrapping = 0U;
inline constexpr std::uint32_t kArithPrefixChecked = 1U;
inline constexpr std::uint32_t kArithPrefixSaturating = 2U;
inline constexpr std::uint32_t kArithPrefixOverflowing = 3U;
inline constexpr std::uint32_t kArithOpAdd = 0U;
inline constexpr std::uint32_t kArithOpSub = 1U;
inline constexpr std::uint32_t kArithOpMul = 2U;
inline constexpr std::uint32_t kArithOpDiv = 3U;
inline constexpr std::uint32_t kArithOpRem = 4U;
inline constexpr std::uint32_t kArithOpShl = 5U;
inline constexpr std::uint32_t kArithOpShr = 6U;

// Operator trait spellings (TTH-015-OQ-011).
inline constexpr std::uint32_t kTraitDrop = 96U;
inline constexpr std::uint32_t kTraitAdd = 97U;
inline constexpr std::uint32_t kTraitSub = 98U;
inline constexpr std::uint32_t kTraitMul = 99U;
inline constexpr std::uint32_t kTraitDiv = 100U;
inline constexpr std::uint32_t kTraitRem = 101U;
inline constexpr std::uint32_t kTraitBitAnd = 102U;
inline constexpr std::uint32_t kTraitBitOr = 103U;
inline constexpr std::uint32_t kTraitBitXor = 104U;
inline constexpr std::uint32_t kTraitShl = 105U;
inline constexpr std::uint32_t kTraitShr = 106U;
inline constexpr std::uint32_t kTraitNeg = 107U;
inline constexpr std::uint32_t kTraitNot = 108U;
inline constexpr std::uint32_t kTraitEq = 109U;
inline constexpr std::uint32_t kTraitOrd = 110U;
inline constexpr std::uint32_t kTraitIndex = 111U;
inline constexpr std::uint32_t kTraitDeref = 112U;

// Attribute spellings; the parser lowers #[derive(Copy)] to the bare kAttrCopy form.
inline constexpr std::uint32_t kAttrRepr = 130U;
inline constexpr std::uint32_t kAttrCopy = 131U;
inline constexpr std::uint32_t kAttrNonExhaustive = 132U;

// Contract clause kinds (TTH-006, TTH-010; the parser-local reads/modifies/
// decreases encodings mirror these constants).
inline constexpr std::uint32_t kContractRequires = 1U;
inline constexpr std::uint32_t kContractEnsures = 2U;
inline constexpr std::uint32_t kContractReads = 3U;
inline constexpr std::uint32_t kContractModifies = 4U;
inline constexpr std::uint32_t kContractDecreases = 5U;

// Named lifetime spellings seeded by the pipeline.
inline constexpr std::uint32_t kLifetimeA = 140U;
inline constexpr std::uint32_t kLifetimeB = 141U;
inline constexpr std::uint32_t kLifetimeC = 142U;
inline constexpr std::uint32_t kLifetimeD = 143U;
inline constexpr std::uint32_t kLifetimeE = 144U;
inline constexpr std::uint32_t kLifetimeF = 145U;

// Reserved spellings rejected in 0.1 (TTH-017 section 16).
inline constexpr std::uint32_t kReservedMacro = 150U;
inline constexpr std::uint32_t kReservedAsync = 151U;
inline constexpr std::uint32_t kReservedAwait = 152U;
inline constexpr std::uint32_t kReservedPinned = 153U;
inline constexpr std::uint32_t kReservedTypeof = 154U;
inline constexpr std::uint32_t kReservedVar = 155U;
inline constexpr std::uint32_t kReservedIn = 156U;
inline constexpr std::uint32_t kReservedOut = 157U;
inline constexpr std::uint32_t kReservedPathAttr = 158U;
inline constexpr std::uint32_t kReservedWildcardImport = 159U;

// Effect mask layout: bits 0..6 follow the Effect enumeration; authorities occupy bits 8..10.
inline constexpr std::uint32_t kEffectBareUnsafeBit = 1U << 6U;
inline constexpr std::uint32_t kEffectAuthorityMemoryBit = 1U << 8U;
inline constexpr std::uint32_t kEffectAuthorityHardwareBit = 1U << 9U;
inline constexpr std::uint32_t kEffectAuthorityPrivilegedBit = 1U << 10U;
inline constexpr std::uint32_t kKnownEffectMask = 0x7FU
    | kEffectAuthorityMemoryBit | kEffectAuthorityHardwareBit | kEffectAuthorityPrivilegedBit;

// Authority index carried by expr_unsafe nodes in Expr::literal_kind.
inline constexpr std::uint32_t kUnsafeAuthorityBare = 0U;
inline constexpr std::uint32_t kUnsafeAuthorityMemory = 1U;
inline constexpr std::uint32_t kUnsafeAuthorityHardware = 2U;
inline constexpr std::uint32_t kUnsafeAuthorityPrivileged = 3U;

// Literal encoding: Expr::literal_kind = base | suffix << kLiteralKindShift.
inline constexpr std::uint32_t kLiteralKindShift = 8U;
inline constexpr std::uint32_t kLiteralBaseInteger = 0U;
inline constexpr std::uint32_t kLiteralBaseFloat = 1U;
inline constexpr std::uint32_t kLiteralBaseChar = 2U;
inline constexpr std::uint32_t kLiteralBaseString = 3U;
inline constexpr std::uint32_t kLiteralBaseTrue = 4U;
inline constexpr std::uint32_t kLiteralBaseFalse = 5U;
inline constexpr std::uint32_t kLiteralBaseNull = 6U;
inline constexpr std::uint32_t kLiteralBaseUnit = 7U;

// Highest valid Unicode scalar value; the bound for char literals and char patterns.
inline constexpr std::uint64_t kCharMaxValue = 0x10FFFFU;

// User identifiers intern at this id and above.
inline constexpr std::uint32_t kFirstUserNameId = 256U;

[[nodiscard]] constexpr auto literal_base(std::uint32_t literal_kind) noexcept -> std::uint32_t {
    return literal_kind & 0xFFU;
}

[[nodiscard]] constexpr auto literal_suffix(std::uint32_t literal_kind) noexcept -> std::uint32_t {
    return literal_kind >> kLiteralKindShift;
}

[[nodiscard]] constexpr auto arith_method_id(std::uint32_t prefix, std::uint32_t op) noexcept -> std::uint32_t {
    return kArithMethodBase + prefix * 8U + op;
}

[[nodiscard]] constexpr auto is_arith_method(std::uint32_t id) noexcept -> bool {
    return id >= kArithMethodBase && id < kArithMethodBase + kArithMethodSpan;
}

[[nodiscard]] constexpr auto arith_method_prefix(std::uint32_t id) noexcept -> std::uint32_t {
    return (id - kArithMethodBase) / 8U;
}

[[nodiscard]] constexpr auto arith_method_op(std::uint32_t id) noexcept -> std::uint32_t {
    return (id - kArithMethodBase) % 8U;
}

[[nodiscard]] constexpr auto is_lifetime_id(std::uint32_t id) noexcept -> bool {
    return id >= kLifetimeA && id <= kLifetimeF;
}

[[nodiscard]] constexpr auto is_reserved_name(std::uint32_t id) noexcept -> bool {
    return (id >= kReservedMacro && id <= kReservedVar) || id == kReservedWildcardImport;
}

[[nodiscard]] constexpr auto is_variance_name(std::uint32_t id) noexcept -> bool {
    return id == kReservedIn || id == kReservedOut;
}

[[nodiscard]] constexpr auto is_builtin_type_name(std::uint32_t id) noexcept -> bool {
    return id >= kTypeU8 && id <= kTypeSelf;
}

// CEP:WHAT: Maps an unsafe-authority index to its single effect-authority bit.
// CEP:WHY: unsafe-authority names must normalize to fixed effect bits (TTH-007-OQ-001).
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for the bare authority or any unknown index, contributing no bit.
// CEP:ASSUMES: authority indexes arrive from the kUnsafeAuthority constants of this header.
// CEP:COST: O(1).
// CEP:EVIDENCE: the unsafe-authority cases of tests/unit/sema/typecheck_reserved_test.cpp.
[[nodiscard]] constexpr auto authority_mask_for(std::uint32_t authority_index) noexcept -> std::uint32_t {
    if (authority_index == kUnsafeAuthorityMemory) {
        return kEffectAuthorityMemoryBit;
    }
    if (authority_index == kUnsafeAuthorityHardware) {
        return kEffectAuthorityHardwareBit;
    }
    if (authority_index == kUnsafeAuthorityPrivileged) {
        return kEffectAuthorityPrivilegedBit;
    }
    return 0U;
}

// CEP:WHAT: Maps a builtin primitive type name id to its TypeKind.
// CEP:WHY: typing and borrow checking must agree on one id-to-kind map for builtin names.
// CEP:STATUS: complete
// CEP:FAILURE: returns TypeKind::error for ids outside the primitive range; callers reject them.
// CEP:ASSUMES: the id names a compiler-reserved spelling seeded into the interner by the driver.
// CEP:COST: O(1) switch dispatch.
// CEP:EVIDENCE: the builtin-type cases of tests/unit/sema/typecheck_test.cpp.
// CEP:ID: SEMA-120
[[nodiscard]] constexpr auto primitive_kind_for(std::uint32_t id) noexcept -> TypeKind {
    switch (id) {
    case kTypeU8: return TypeKind::u8;
    case kTypeU16: return TypeKind::u16;
    case kTypeU32: return TypeKind::u32;
    case kTypeU64: return TypeKind::u64;
    case kTypeUsize: return TypeKind::usize;
    case kTypeI8: return TypeKind::i8;
    case kTypeI16: return TypeKind::i16;
    case kTypeI32: return TypeKind::i32;
    case kTypeI64: return TypeKind::i64;
    case kTypeIsize: return TypeKind::isize;
    case kTypeF32: return TypeKind::f32;
    case kTypeF64: return TypeKind::f64;
    case kTypeBool: return TypeKind::bool_;
    case kTypeChar: return TypeKind::char_;
    default: return TypeKind::error;
    }
}

}

// CEP:ID: SEMA-001
