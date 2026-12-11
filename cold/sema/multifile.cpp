// CEP:FILE: cold/sema/multifile.cpp
// CEP:WHAT: CrossFileModel construction: header collection, duplicate-path rejection, import resolution with duplicate and self-import rejection, and the deterministic Kahn ordering with cycle rejection.
// CEP:WHY: Cross-file name resolution is only sound when imports resolve and files check in dependency order; this unit owns those rules so the type checker consumes one validated model (TTH-002 sections 2.3 and 13.2).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: every invalid header form emits exactly one diagnostic per offending site; the model still returns a partial order so later stages can run after any diagnostic.
// CEP:ASSUMES: module path and import ids come from one shared interner; file ids equal the module span positions; bounded by core::k_max_input_files.
// CEP:COST: O(files^2) validation and ordering; one diagnostic per invalid site.
// CEP:EVIDENCE: tests/unit/sema/multifile_test.cpp asserts each rejection row and the dependency order.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "tether/core/limits.hpp"
#include "tether/sema/multifile.hpp"

namespace tether::sema {

namespace {

// CEP:WHAT: Emits one name-stage diagnostic for a multi-file header violation.
// CEP:WHY: Header violations are name-resolution facts and share the name stage with the cross-file reference diagnostics.
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the sink's bounded storage.
// CEP:ASSUMES: the sink outlives the build call.
// CEP:COST: O(1) per diagnostic.
// CEP:EVIDENCE: multifile rejection rows.
auto emit_header_diag(core::DiagSink& sink, core::DiagId id, const core::SourceRange& range) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::name;
    diagnostic.severity = core::Severity::error;
    diagnostic.range = range;
    sink.emit(diagnostic);
}

}  // namespace

// CEP:ID: SEMA-401
// CEP:WHAT: Builds the model: collects headers and imports, rejects duplicate module paths, unknown, duplicate, and self imports, and orders files by import dependencies.
// CEP:WHY: One deterministic validation pass keeps every cross-file rule testable and gives the type checker a single trusted model.
// CEP:STATUS: complete
// CEP:FAILURE: returns a model whose check_order still lists every file; cycle leftovers append in ascending file id so later stages remain deterministic.
// CEP:ASSUMES: modules arrive in input order; the interner is shared across their parsers.
// CEP:COST: O(files^2) for validation, resolution, and the selection-based topological sort.
// CEP:EVIDENCE: multifile_test asserts each rejection and the exact order.
auto CrossFileModel::build(std::span<ast::Module* const> modules,
                           core::DiagSink& sink) noexcept -> CrossFileModel {
    CrossFileModel model{};
    model.files_.reserve(modules.size());
    for (std::size_t index = 0; index < modules.size(); index += 1U) {
        const ast::Module* module = modules[index];
        ProgramFile file{};
        file.module = module;
        file.file_id = static_cast<std::uint32_t>(index);
        if (module != nullptr) {
            file.module_path_id = module->module_path_id;
            if (module->imports != nullptr) {
                file.import_path_ids.reserve(module->import_count);
                for (std::uint32_t entry = 0U; entry < module->import_count; entry += 1U) {
                    const ast::UseDecl* import = module->imports[entry];
                    if (import != nullptr) {
                        file.import_path_ids.push_back(import->path_id);
                    }
                }
            }
        }
        model.files_.push_back(file);
    }
    if (model.files_.empty() || model.files_.size() > core::k_max_input_files) {
        return model;
    }

    // Duplicate module paths: the second declaration in input order is named.
    for (std::size_t outer = 0; outer < model.files_.size(); outer += 1U) {
        const ProgramFile& file = model.files_[outer];
        if (file.module_path_id == 0U) {
            continue;
        }
        for (std::size_t inner = 0U; inner < outer; inner += 1U) {
            if (model.files_[inner].module_path_id == file.module_path_id
                && file.module != nullptr) {
                emit_header_diag(sink, core::DiagId::module_duplicate_path, file.module->module_range);
            }
        }
    }

    // Import resolution: unknown targets, duplicates within a file, self-imports.
    for (const ProgramFile& file : model.files_) {
        std::vector<std::uint32_t> seen{};
        seen.reserve(file.import_path_ids.size());
        for (std::uint32_t import_id : file.import_path_ids) {
            if (import_id == 0U) {
                continue;
            }
            bool duplicate = false;
            for (const std::uint32_t earlier : seen) {
                if (earlier == import_id) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                emit_header_diag(sink, core::DiagId::module_duplicate_import, file.module != nullptr
                    ? file.module->module_range : core::SourceRange{});
                continue;
            }
            seen.push_back(import_id);
            if (import_id == file.module_path_id) {
                emit_header_diag(sink, core::DiagId::module_unknown_import, file.module != nullptr
                    ? file.module->module_range : core::SourceRange{});
                continue;
            }
            bool resolved = false;
            for (const ProgramFile& other : model.files_) {
                if (other.file_id != file.file_id && other.module_path_id == import_id) {
                    resolved = true;
                    break;
                }
            }
            if (!resolved) {
                emit_header_diag(sink, core::DiagId::module_unknown_import, file.module != nullptr
                    ? file.module->module_range : core::SourceRange{});
            }
        }
    }

    // Dependency order (Kahn, ascending file id ties): a file checks after every
    // module it imports; unresolved imports contribute no edge.
    const std::size_t count = model.files_.size();
    std::vector<std::uint32_t> indegree(count, 0U);
    std::vector<std::vector<std::uint32_t>> dependents(count);
    for (std::size_t index = 0; index < count; index += 1U) {
        const ProgramFile& file = model.files_[index];
        for (const std::uint32_t import_id : file.import_path_ids) {
            for (std::size_t other = 0U; other < count; other += 1U) {
                const ProgramFile& target = model.files_[other];
                if (target.file_id != file.file_id && target.module_path_id == import_id) {
                    indegree[index] += 1U;
                    dependents[other].push_back(static_cast<std::uint32_t>(index));
                    break;
                }
            }
        }
    }
    std::vector<bool> emitted(count, false);
    for (std::size_t emitted_count = 0; emitted_count < count; emitted_count += 1U) {
        std::size_t chosen = count;
        for (std::size_t candidate = 0U; candidate < count; candidate += 1U) {
            if (!emitted[candidate] && indegree[candidate] == 0U) {
                chosen = candidate;
                break;
            }
        }
        if (chosen == count) {
            // Import cycle: every remaining file still has unresolved dependencies.
            for (std::size_t leftover = 0U; leftover < count; leftover += 1U) {
                if (!emitted[leftover] && model.files_[leftover].module != nullptr) {
                    emit_header_diag(sink, core::DiagId::name_cycle,
                                     model.files_[leftover].module->module_range);
                    emitted[leftover] = true;
                    model.check_order_.push_back(model.files_[leftover].file_id);
                }
            }
            break;
        }
        emitted[chosen] = true;
        model.check_order_.push_back(model.files_[chosen].file_id);
        for (const std::uint32_t dependent : dependents[chosen]) {
            indegree[dependent] -= 1U;
        }
    }
    return model;
}

// CEP:WHAT: Reports whether the importing file's header imports the defining file's module path.
// CEP:WHY: Cross-file references are legal only through an explicit import of the defining module (TTH-002 section 2.3).
// CEP:STATUS: complete
// CEP:FAILURE: returns false for unknown ids, headerless defining files, and missing imports.
// CEP:ASSUMES: ids name files of this model.
// CEP:COST: O(imports) scan.
// CEP:EVIDENCE: multifile import rows and the cross-file sema rows.
auto CrossFileModel::is_imported(const std::uint32_t importing_file_id,
                                 const std::uint32_t defining_file_id) const noexcept -> bool {
    if (importing_file_id >= files_.size() || defining_file_id >= files_.size()) {
        return false;
    }
    const std::uint32_t defining_path = files_[defining_file_id].module_path_id;
    if (defining_path == 0U) {
        return false;
    }
    for (const std::uint32_t import_id : files_[importing_file_id].import_path_ids) {
        if (import_id == defining_path) {
            return true;
        }
    }
    return false;
}

// CEP:WHAT: Returns the validated dependency order of file ids.
// CEP:STATUS: complete
// CEP:FAILURE: none; the order always lists every file.
// CEP:ASSUMES: called after build.
// CEP:COST: O(1).
// CEP:EVIDENCE: multifile order row.
auto CrossFileModel::check_order() const noexcept -> const std::vector<std::uint32_t>& {
    return check_order_;
}

}

// CEP:ID: SEMA-402
