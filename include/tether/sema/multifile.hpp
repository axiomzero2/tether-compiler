// CEP:FILE: include/tether/sema/multifile.hpp
// CEP:WHAT: The multi-file program model: per-file module paths and imports, cross-file validation diagnostics, and the deterministic dependency order for checking.
// CEP:WHY: TTH-002 sections 2.3 and 13.2 make a program a set of compilation units whose module headers and imports must resolve against each other; cross-file name visibility keys on this model, so its rules live in one unit beside the name-resolution contract.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: build emits module_duplicate_path, module_unknown_import, module_duplicate_import, and name_cycle diagnostics through the sink; every accessor stays total and returns conservative answers (not imported) for unknown ids.
// CEP:ASSUMES: modules were produced by the parser over one shared interner, so module-path and import path ids are comparable across files; file ids are the module span positions in input order.
// CEP:COST: O(files^2) validation and ordering, bounded by core::k_max_input_files; no heap beyond the per-file import vectors.
// CEP:EVIDENCE: tests/unit/sema/multifile_test.cpp asserts every rejection and the dependency order.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/diag.hpp"

namespace tether::sema {

// One parsed compilation unit with its header model (TTH-002 section 2.3).
struct ProgramFile {
    const ast::Module* module = nullptr;
    std::uint32_t file_id = 0;
    std::uint32_t module_path_id = 0;  // 0 = headerless unit; cannot be imported.
    std::vector<std::uint32_t> import_path_ids{};
};

// CEP:WHAT: Validates the module headers and imports of a multi-file program and computes the deterministic check order.
// CEP:WHY: Files must check in import-dependency order so signatures, field types, and global initializers see the declarations they import; ties break by ascending file id, and import cycles are named rejections.
// CEP:STATUS: complete
// CEP:FAILURE: duplicate module paths, unknown or duplicate imports, self-imports, and import cycles emit their diagnostics exactly once per offending site.
// CEP:ASSUMES: the shared interner makes path ids comparable; a self-import is reported as module_unknown_import because a unit cannot import itself as a different module.
// CEP:COST: O(files^2) worst case for validation and ordering.
// CEP:EVIDENCE: multifile_test rows for every diagnostic and the order assertion.
class CrossFileModel {
public:
    [[nodiscard]] static auto build(std::span<ast::Module* const> modules,
                                    core::DiagSink& sink) noexcept -> CrossFileModel;

    // Whether the importing file's header imports the defining file's module
    // path; headerless defining files are never importable.
    [[nodiscard]] auto is_imported(std::uint32_t importing_file_id,
                                   std::uint32_t defining_file_id) const noexcept -> bool;

    // File ids in dependency order (imported modules first, ties by ascending id).
    [[nodiscard]] auto check_order() const noexcept -> const std::vector<std::uint32_t>&;

private:
    std::vector<ProgramFile> files_{};
    std::vector<std::uint32_t> check_order_{};
};

}

// CEP:ID: SEMA-400
