// CEP:FILE: include/tether/core/limits.hpp
// CEP:WHAT: Compile-time limits for lexer, parser, and semantic analysis depths and capacities.
// CEP:WHY: Every hot-path search and recursion depth must be bounded and the bound must be a named constant, not a magic number (Law 7; TTH-017 OQ-052).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: static_assert range checks at compile time; runtime exhaustion emits driver_capacity_exceeded.
// CEP:ASSUMES: limits fit a 64-bit host with the default 256 MiB arena reservation.
// CEP:COST: compile-time constants only.
// CEP:EVIDENCE: unit tests assert boundary behavior at each limit.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tether::core {

inline constexpr std::size_t k_max_source_bytes = 256U * 1024U * 1024U;
inline constexpr std::size_t k_max_tokens = 4U * 1024U * 1024U;
inline constexpr std::size_t k_max_parse_depth = 512U;
inline constexpr std::size_t k_max_match_arms = 4096U;
inline constexpr std::size_t k_max_generic_depth = 32U;
inline constexpr std::size_t k_max_struct_fields = 1024U;
inline constexpr std::size_t k_max_ident_bytes = 256U;
inline constexpr std::size_t k_max_string_bytes = 4096U;
inline constexpr std::size_t k_max_integer_digits = 20U;
inline constexpr std::size_t k_max_interner_entries = 65536U;
inline constexpr std::uint32_t k_max_input_files = 4096U;
inline constexpr std::size_t k_max_fixed_block_bytes = 8U * 1024U * 1024U;
inline constexpr std::uint32_t k_max_instantiations = 10000U;
inline constexpr std::uint32_t k_max_instantiation_depth = 64U;

static_assert(k_max_parse_depth >= 8U, "parse depth must accommodate the minimum grammar nesting");
static_assert(k_max_integer_digits == 20U, "u64 decimal literals have at most 20 digits");
static_assert(k_max_fixed_block_bytes <= 16U * 1024U * 1024U, "fixed blocks stay within one arena segment");

}

// CEP:ID: CORE-004
