// CEP:FILE: cold/ir/tir_build_decl.cpp
// CEP:WHAT: TirBuilder declaration and frame scaffolding: #[repr] attribute decoding, struct registration and field layout, enum variant registration, per-function assembly into TirFunction with parameter binding and entry-hoisted allocas, and the module build driver that registers aggregates, numbers extern callees, and lowers every checked function.
// CEP:WHY: Struct and enum registration must complete for every module item before field layout and function lowering run, so nested struct references and extern callee ids resolve regardless of declaration order and the fixed walk fixes value, block, and callee ids (TTH-005 section 32 amendment).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits lower/type/name diagnostics through the sink; unresolvable field types are skipped with layout kept deterministic; arena exhaustion is reported as driver_capacity_exceeded and build returns false on any error.
// CEP:ASSUMES: the checked program is complete and error-free; the name-text hook resolves interned repr argument text; extern callee ids count extern declarations in order from 1, with 0 reserved for tether_panic; TIR block 0 is the entry block.
// CEP:COST: one arena allocation per instruction plus one per struct and per field type; build is a fixed O(program size) walk.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout, packed/align, and function-assembly cases; full-pipeline IR in tests/conformance/conformance_main.cpp.

#include "tether/ir/tir.hpp"

#include <cstddef>
#include <memory>
#include <new>
#include <string_view>
#include <utility>

#include "tether/sema/names.hpp"

namespace tether::ir {
namespace {

template <typename T>
auto arena_array(core::BumpArena& arena, std::size_t count) noexcept -> T* {
    if (count == 0) {
        return nullptr;
    }
    void* raw = arena.allocate(count * sizeof(T), alignof(T));
    if (raw == nullptr) {
        return nullptr;
    }
    T* items = static_cast<T*>(raw);
    for (std::size_t index = 0; index < count; ++index) {
        new (static_cast<void*>(items + index)) T{};
    }
    return items;
}

// Length of the "align(" prefix in a #[repr(align(N))] argument and the decimal
// radix used to accumulate N.
constexpr std::size_t k_align_prefix_length = 6;
constexpr std::uint32_t k_decimal_radix = 10;

// CEP:WHAT: Decodes a #[repr(...)] attribute argument into a packed flag and an explicit alignment.
// CEP:WHY: Layout must honor repr(packed) and repr(align(N)) deterministically at TIR level (TTH-003 section 17).
// CEP:STATUS: complete
// CEP:FAILURE: unknown or unresolvable argument text keeps the natural layout; no diagnostic (attribute text is free-form).
// CEP:ASSUMES: the name-text hook resolves the interned argument text; "packed" and "align(N)" are the recognized spellings.
// CEP:COST: O(argument bytes).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp packed and align layout cases.
// CEP:ID: TIR-118
auto decode_repr_attribute(const ast::Attribute& attribute, NameTextResolver resolver,
                           void* resolver_context, bool* packed,
                           std::uint32_t* explicit_align) noexcept -> void {
    if (attribute.name_id != sema::builtin::kAttrRepr || !attribute.has_args) {
        return;
    }
    std::string_view text;
    if (resolver == nullptr || !resolver(resolver_context, attribute.args_text_id, &text)) {
        return;
    }
    if (text.find("packed") != std::string_view::npos) {
        *packed = true;
    }
    const std::size_t align_at = text.find("align(");
    if (align_at != std::string_view::npos) {
        std::uint32_t value = 0U;
        std::size_t cursor = align_at + k_align_prefix_length;
        while (cursor < text.size() && text[cursor] >= '0' && text[cursor] <= '9') {
            value = value * k_decimal_radix + static_cast<std::uint32_t>(text[cursor] - '0');
            cursor += 1U;
        }
        if (value != 0U) {
            *explicit_align = value;
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Function assembly.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers one checked function into a TirFunction with assembled blocks and panic epilogues.
// CEP:WHY: This is the per-function entry point that binds parameters, lowers the body, and assembles arena-backed blocks with entry-hoisted allocas; extern declarations carry an empty entry block.
// CEP:STATUS: complete
// CEP:FAILURE: diagnostics for unresolvable types or unsupported constructs; returns null on arena exhaustion.
// CEP:ASSUMES: the borrow checker accepted the body; the type checker guarantees non-unit bodies either return explicitly or diverge, so fall-through lowers to unreachable.
// CEP:COST: O(AST size) with one arena allocation per instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; conformance positive case.
// CEP:ID: TIR-122
[[nodiscard]] auto TirBuilder::FunctionState::lower_function(
    const sema::FunctionModel& model) noexcept -> TirFunction* {
    decl = model.decl;
    function = arena->make<TirFunction>();
    if (function == nullptr || decl == nullptr) {
        arena_failed = true;
        return nullptr;
    }
    function->name_id = decl->name_id;
    function->effects_mask = decl->effects_mask != 0 ? decl->effects_mask : model.effects_mask;
    function->is_extern = decl->is_extern;
    function->is_exported = !decl->is_extern;
    function->return_type = model.return_type != nullptr
                                ? tir_type_from_sema(*model.return_type)
                                : resolve_type(decl->return_type);

    function->param_count = decl->param_count;
    function->params = arena_array<TirParam*>(*arena, decl->param_count);
    if (decl->param_count != 0 && function->params == nullptr) {
        arena_failed = true;
        return nullptr;
    }

    pending.emplace_back();
    current_block = 0;
    current_terminated = false;
    push_scope();

    for (std::uint32_t index = 0; index < decl->param_count; ++index) {
        const ast::Param* param = decl->params[index];
        TirParam* tir_param = arena->make<TirParam>();
        if (param == nullptr || tir_param == nullptr) {
            arena_failed = true;
            return nullptr;
        }
        const TirType type = resolve_type(param->type);
        tir_param->name_id = param->name_id;
        tir_param->value = fresh_value(type);
        function->params[index] = tir_param;
        Binding binding{};
        binding.name_id = param->name_id;
        binding.type = type;
        if (param->is_mut) {
            binding.direct = false;
            const TirValue cell = emit_alloca(type, 0);
            binding.value = cell;
            emit_store(cell, tir_param->value, 0, 0);
        } else {
            binding.direct = true;
            binding.value = tir_param->value;
        }
        scopes.front().bindings.push_back(binding);
    }

    if (!decl->is_extern && decl->body != nullptr) {
        const ExprResult tail = lower_block_value(*decl->body);
        if (!current_terminated && !tail.terminated) {
            if (function->return_type.kind == sema::TypeKind::unit) {
                emit_return(TirValue{}, false);
            } else {
                emit_unreachable();
            }
        }
    }

    append_panic_epilogues();

    function->block_count = static_cast<std::uint32_t>(pending.size());
    function->blocks = arena_array<TirBlock*>(*arena, pending.size());
    if (!pending.empty() && function->blocks == nullptr) {
        arena_failed = true;
        return nullptr;
    }
    for (std::size_t index = 0; index < pending.size(); ++index) {
        TirBlock* block = arena->make<TirBlock>();
        if (block == nullptr) {
            arena_failed = true;
            return nullptr;
        }
        block->id = static_cast<std::uint32_t>(index);
        std::vector<TirInstruction*>& instructions = pending[index];
        if (index == 0 && !entry_allocas.empty()) {
            instructions.insert(instructions.begin(), entry_allocas.begin(),
                                entry_allocas.end());
        }
        block->instruction_count = static_cast<std::uint32_t>(instructions.size());
        block->instructions = arena_array<TirInstruction*>(*arena, instructions.size());
        if (!instructions.empty() && block->instructions == nullptr) {
            arena_failed = true;
            return nullptr;
        }
        for (std::size_t item = 0; item < instructions.size(); ++item) {
            block->instructions[item] = instructions[item];
        }
        function->blocks[index] = block;
    }
    return function;
}

// ---------------------------------------------------------------------------
// Struct and enum registration.
// ---------------------------------------------------------------------------

// CEP:WHAT: Registers a struct declaration with its repr and explicit alignment, before layout.
// CEP:WHY: Registration must complete for every module struct before any field layout runs, so nested struct references resolve regardless of declaration order.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed; duplicates are skipped.
// CEP:ASSUMES: layout_registered_struct runs for each registration in a second pass; repr text resolves through the name-text hook.
// CEP:COST: O(attributes) per struct.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-119
auto TirBuilder::FunctionState::collect_struct(const ast::StructDecl& struct_decl) noexcept
    -> void {
    for (const StructEntry& existing : structs) {
        if (existing.name_id == struct_decl.name_id) {
            return;
        }
    }
    StructEntry entry{};
    entry.name_id = struct_decl.name_id;
    bool packed = false;
    std::uint32_t explicit_align = 0U;
    for (std::uint32_t index = 0; index < struct_decl.attributes.count; ++index) {
        const ast::Attribute* attribute = struct_decl.attributes.items[index];
        if (attribute != nullptr) {
            decode_repr_attribute(*attribute, resolver, resolver_context, &packed,
                                  &explicit_align);
        }
    }
    entry.repr = packed ? k_struct_repr_packed : k_struct_repr_natural;
    entry.alignment = explicit_align > 1U ? explicit_align : 1U;
    structs.push_back(std::move(entry));
}

// CEP:WHAT: Resolves field types and computes offsets, alignment, and size for one registered struct in declaration order.
// CEP:WHY: Field access, assignment, type resolution, and size_of/align_of need offsets, alignment, and per-field types (TTH-003 section 14); packed repr drops inter-field padding.
// CEP:STATUS: complete
// CEP:FAILURE: fields with unresolvable types are skipped; the resulting layout stays deterministic.
// CEP:ASSUMES: the entry for this struct was pushed by collect_struct; packed repr forces one-byte field alignment; nested structs declared earlier are already laid out.
// CEP:COST: O(field count) with O(fields) lookups for nested aggregates.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-120
auto TirBuilder::FunctionState::layout_registered_struct(
    const ast::StructDecl& struct_decl) noexcept -> void {
    StructEntry* entry = nullptr;
    for (StructEntry& candidate : structs) {
        if (candidate.name_id == struct_decl.name_id) {
            entry = &candidate;
        }
    }
    if (entry == nullptr || !entry->field_name_ids.empty()) {
        return;
    }
    const bool packed = entry->repr == k_struct_repr_packed;
    std::uint64_t offset = 0;
    std::uint32_t max_align = entry->alignment;
    for (std::uint32_t index = 0; index < struct_decl.field_count; ++index) {
        const ast::Field* field = struct_decl.fields[index];
        if (field == nullptr || field->type == nullptr) {
            continue;
        }
        const TirType field_type = resolve_type(field->type);
        const std::uint64_t field_size = tir_type_size(field_type, structs, 0);
        const std::uint32_t field_align =
            packed ? 1U : tir_type_align(field_type, structs, 0);
        max_align = field_align > max_align ? field_align : max_align;
        offset = packed ? offset : round_up_to(offset, field_align == 0U ? 1U : field_align);
        entry->field_name_ids.push_back(field->name_id);
        entry->field_offsets.push_back(static_cast<std::uint32_t>(offset));
        entry->field_types.push_back(field_type);
        offset += field_size;
    }
    entry->alignment = max_align;
    entry->size_bytes = round_up_to(offset, max_align);
}

// CEP:WHAT: Records enum variants with their implicit or explicit discriminants.
// CEP:WHY: The question operator and enum-shaped matches need constant discriminants (Ok/Some default to their declared value, otherwise the first variant).
// CEP:STATUS: complete
// CEP:FAILURE: none; duplicate enums are skipped.
// CEP:ASSUMES: implicit discriminants count variants in declaration order from zero.
// CEP:COST: O(variants) per enum.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp question-discriminant case.
// CEP:ID: TIR-121
auto TirBuilder::FunctionState::collect_enum(const ast::EnumDecl& enum_decl) noexcept -> void {
    for (const std::uint32_t existing : enum_ids) {
        if (existing == enum_decl.name_id) {
            return;
        }
    }
    enum_ids.push_back(enum_decl.name_id);
    EnumEntry entry{};
    entry.name_id = enum_decl.name_id;
    for (std::uint32_t index = 0; index < enum_decl.variant_count; ++index) {
        const ast::EnumVariant* variant = enum_decl.variants[index];
        if (variant == nullptr) {
            continue;
        }
        EnumVariantEntry record{};
        record.name_id = variant->name_id;
        record.discriminant = variant->discriminant_explicit
                                  ? variant->discriminant
                                  : static_cast<std::uint64_t>(index);
        entry.variants.push_back(record);
    }
    enums.push_back(std::move(entry));
}

// ---------------------------------------------------------------------------
// Builder front end.
// ---------------------------------------------------------------------------

TirBuilder::TirBuilder(core::BumpArena& arena, core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink) {}

TirBuilder::~TirBuilder() = default;

// CEP:WHAT: Installs the name-text resolution hook used across all lowering units.
// CEP:WHY: Primitive type names, method names, enum variants, and repr arguments match by source text because interner ids are source-dependent.
// CEP:STATUS: complete
// CEP:FAILURE: none; stores the hook and context verbatim.
// CEP:ASSUMES: called before build; the hook stays valid for the builder's lifetime.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp resolution cases.
auto TirBuilder::set_name_text_resolver(void* resolver_context,
                                        NameTextResolver resolver) noexcept -> void {
    resolver_context_ = resolver_context;
    resolver_ = resolver;
}

// CEP:WHAT: Emits one lower-stage error diagnostic and counts it in the builder tally.
// CEP:WHY: Capacity and protocol failures must surface as counted diagnostics so build can report them to the driver.
// CEP:STATUS: complete
// CEP:FAILURE: none; always emits through the sink.
// CEP:ASSUMES: the sink outlives the builder.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp capacity cases.
auto TirBuilder::emit(core::DiagId id) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::lower;
    diagnostic.severity = core::Severity::error;
    sink_->emit(diagnostic);
    errors_ += 1U;
}

// CEP:WHAT: Builds the TIR module: registers aggregates and the extern table, populates TirStruct entries, and lowers every checked function in declaration order.
// CEP:WHY: Structs and the extern callee table must exist before function lowering so field offsets, layout constants, and extern callee ids are available; a fixed walk order fixes value and block ids.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any diagnostic was emitted or the arena was exhausted (driver_capacity_exceeded).
// CEP:ASSUMES: the checked program is complete and error-free; extern callee ids count extern declarations in order from 1, with 0 reserved for tether_panic.
// CEP:COST: O(program size) with one arena allocation per instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; tests/conformance/conformance_main.cpp.
// CEP:ID: TIR-123
auto TirBuilder::build(const sema::CheckedProgram& program) noexcept -> bool {
    std::unique_ptr<FunctionState> state{new (std::nothrow) FunctionState()};
    if (state == nullptr) {
        emit(core::DiagId::driver_capacity_exceeded);
        return false;
    }
    state_ = std::move(state);
    FunctionState& st = *state_;
    st.owner = this;
    st.errors = &errors_;
    st.arena = arena_;
    st.sink = sink_;
    st.resolver_context = resolver_context_;
    st.resolver = resolver_;
    st.next_value_id = &next_value_id_;

    if (program.module != nullptr) {
        for (std::uint32_t index = 0; index < program.module->item_count; ++index) {
            const ast::Node* item = program.module->items[index];
            if (item == nullptr) {
                continue;
            }
            if (item->kind == ast::NodeKind::struct_decl) {
                st.collect_struct(*static_cast<const ast::StructDecl*>(item));
            } else if (item->kind == ast::NodeKind::enum_decl) {
                st.collect_enum(*static_cast<const ast::EnumDecl*>(item));
            } else if (item->kind == ast::NodeKind::union_decl) {
                st.union_ids.push_back(static_cast<const ast::UnionDecl*>(item)->name_id);
            }
        }
        for (std::uint32_t index = 0; index < program.module->item_count; ++index) {
            const ast::Node* item = program.module->items[index];
            if (item != nullptr && item->kind == ast::NodeKind::struct_decl) {
                st.layout_registered_struct(*static_cast<const ast::StructDecl*>(item));
            }
        }
    }
    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        if (model.return_type == nullptr) {
            continue;
        }
        const sema::TypeKind kind = model.return_type->kind;
        if (kind_is_scalar(kind) && model.return_type->name_id != 0) {
            st.learned_kinds.emplace_back(model.return_type->name_id, kind);
        }
    }
    std::uint32_t extern_count = 0;
    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        FunctionState::FunctionEntry entry{};
        if (model.decl != nullptr) {
            entry.name_id = model.decl->name_id;
            entry.decl = model.decl;
            entry.is_extern = model.decl->is_extern;
        }
        entry.index = index;
        if (entry.is_extern) {
            extern_count += 1U;
            entry.extern_callee_id = extern_count;
        }
        st.functions.push_back(entry);
    }
    populate_module_structs();

    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        FunctionState::FunctionEntry& entry = st.functions[index];
        if (entry.decl != nullptr) {
            entry.return_type = model.return_type != nullptr
                                    ? st.tir_type_from_sema(*model.return_type)
                                    : st.resolve_type(entry.decl->return_type);
            for (std::uint32_t param = 0; param < entry.decl->param_count; ++param) {
                const ast::Param* decl_param = entry.decl->params[param];
                entry.param_types.push_back(decl_param != nullptr
                                                ? st.resolve_type(decl_param->type)
                                                : TirType{});
            }
        }
        st.decl = nullptr;
        st.function = nullptr;
        st.entry_allocas.clear();
        st.pending.clear();
        st.current_block = 0;
        st.current_terminated = false;
        st.scopes.clear();
        st.defers.clear();
        st.loops.clear();
        for (std::uint32_t slot = 0; slot < k_panic_reason_count; ++slot) {
            st.panic_block_ids[slot] = 0;
            st.panic_block_used[slot] = false;
        }
        TirFunction* built = st.lower_function(model);
        if (built == nullptr) {
            emit(core::DiagId::driver_capacity_exceeded);
            return false;
        }
        if (module_.functions == nullptr) {
            module_.function_count = program.function_count;
            module_.functions = arena_array<TirFunction*>(*arena_, program.function_count);
        }
        if (module_.functions == nullptr) {
            emit(core::DiagId::driver_capacity_exceeded);
            return false;
        }
        module_.functions[index] = built;
    }
    if (st.arena_failed) {
        emit(core::DiagId::driver_capacity_exceeded);
        return false;
    }
    return errors_ == 0;
}

// CEP:WHAT: Allocates the module-level TirStruct entries from the registered layout table.
// CEP:WHY: The emitter consumes struct sizes, alignments, field types, and repr bytes from TirModule.structs; the TIR-level layout must be complete before emission.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed and truncates the table; build reports capacity.
// CEP:ASSUMES: called after struct registration and layout, before function lowering begins.
// CEP:COST: one arena allocation per struct plus one per field type.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-124
auto TirBuilder::populate_module_structs() noexcept -> void {
    FunctionState& st = *state_;
    if (st.structs.empty()) {
        return;
    }
    module_.struct_count = static_cast<std::uint32_t>(st.structs.size());
    module_.structs = arena_array<TirStruct*>(*arena_, st.structs.size());
    if (module_.structs == nullptr) {
        st.arena_failed = true;
        module_.struct_count = 0;
        return;
    }
    for (std::size_t index = 0; index < st.structs.size(); ++index) {
        const StructEntry& entry = st.structs[index];
        TirStruct* record = arena_->make<TirStruct>();
        if (record == nullptr) {
            st.arena_failed = true;
            module_.struct_count = static_cast<std::uint32_t>(index);
            return;
        }
        record->name_id = entry.name_id;
        record->field_count = static_cast<std::uint32_t>(entry.field_types.size());
        record->field_types = arena_array<TirType>(*arena_, entry.field_types.size());
        if (!entry.field_types.empty() && record->field_types == nullptr) {
            st.arena_failed = true;
            record->field_count = 0;
        } else {
            for (std::size_t field = 0; field < entry.field_types.size(); ++field) {
                record->field_types[field] = entry.field_types[field];
            }
        }
        record->size_bytes = entry.size_bytes;
        record->alignment = entry.alignment;
        record->repr = entry.repr;
        module_.structs[index] = record;
    }
}

auto TirBuilder::result() const noexcept -> const TirModule& {
    return module_;
}

auto TirBuilder::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}  // namespace tether::ir
