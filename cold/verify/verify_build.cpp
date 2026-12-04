// CEP:FILE: cold/verify/verify_build.cpp
// CEP:WHAT: Lifecycle entry points of the verification engine (TTH-006):
// Engine construction, the name-text resolver hook, and the error count; the
// bounded encoder lives in verify_encode.cpp and obligation generation in
// verify_generate.cpp over the shared contract of verify_internal.hpp.
// CEP:WHY: The public Engine surface of verify.hpp needs one definition home
// for its lifecycle members, split away from the encoder and generator units
// that share the internal encoding vocabulary.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the engine contract; a missing resolver or a
// rejected id makes the encoder fall back to deterministic synthetic names.
// CEP:ASSUMES: the arena and diagnostic sink outlive the engine.
// CEP:COST: constant per call.
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp.

#include "tether/verify/verify_internal.hpp"

namespace tether::verify {

// ---------------------------------------------------------------------------
// Engine entry points.
// ---------------------------------------------------------------------------

Engine::Engine(core::BumpArena& arena, core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink) {}

// CEP:WHAT: Installs the name-text hook used for identifier display in
// encodings.
// CEP:WHY: Deterministic obligation ids and SMT symbols need the parser-owned
// interner text; the engine forwards the hook to the encoder and generator.
// CEP:STATUS: complete
// CEP:FAILURE: none; a null resolver or a rejected id falls back to synthetic
// _id names inside the encoder.
// CEP:ASSUMES: the resolver context outlives the engine.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp resolver cases.
auto Engine::set_name_text_resolver(void* context, ir::NameTextResolver resolver) noexcept
    -> void {
    resolver_context_ = context;
    resolver_ = resolver;
}

auto Engine::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}  // namespace tether::verify
