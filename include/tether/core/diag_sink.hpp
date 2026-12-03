// CEP:FILE: include/tether/core/diag_sink.hpp
// CEP:WHAT: Concrete DiagSink implementation with deterministic sorted storage, canonical diagnostic text, and collection helpers.
// CEP:WHY: Compiler stages and unit tests need one bounded, order-stable diagnostic record plus a canonical text rendering (TTH-002 section 15.3).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; storage is capped at kMaxStoredDiagnostics and further records are still counted but not retained.
// CEP:ASSUMES: one sink instance per compilation; records are appended from a single thread; the message table covers every DiagId.
// CEP:COST: O(n) sorted insert per record on a bounded vector; one string allocation per format call; counting is allocation-free.
// CEP:EVIDENCE: sema unit tests assert diagnostic ids through this sink; conformance tests render its text form.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "tether/core/diag.hpp"

namespace tether::core {

// Upper bound on retained records; beyond it records are counted only.
inline constexpr std::size_t kMaxStoredDiagnostics = 4096U;

class CountingSink final : public DiagSink {
public:
    auto emit(const Diagnostic& diagnostic) -> void override;
    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t override;
    [[nodiscard]] auto warning_count() const noexcept -> std::uint32_t override;
    [[nodiscard]] auto note_count() const noexcept -> std::uint32_t;
    [[nodiscard]] auto total_count() const noexcept -> std::uint32_t;
    [[nodiscard]] auto diagnostics() const noexcept -> const std::vector<Diagnostic>&;

private:
    auto insert_sorted(const Diagnostic& diagnostic) -> void;

    std::vector<Diagnostic> records_{};
    std::uint32_t errors_ = 0;
    std::uint32_t warnings_ = 0;
    std::uint32_t notes_ = 0;
};

[[nodiscard]] auto diagnostic_severity_name(Severity severity) noexcept -> std::string_view;
[[nodiscard]] auto diagnostic_stage_name(Stage stage) noexcept -> std::string_view;
[[nodiscard]] auto diagnostic_message(DiagId id) noexcept -> std::string_view;
[[nodiscard]] auto diagnostic_order_less(const Diagnostic& left, const Diagnostic& right) noexcept -> bool;
[[nodiscard]] auto format_diagnostic(const Diagnostic& diagnostic) -> std::string;
[[nodiscard]] auto collect_diagnostics(const CountingSink& sink) -> std::vector<Diagnostic>;

}

// CEP:ID: DIAG-001
