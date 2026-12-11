// CEP:FILE: cold/sema/typecheck.cpp
// CEP:WHAT: TypeChecker entry, TypeKind predicate definitions, scope management, function-body checking, and the two-phase module walk that fills the CheckedProgram model (TTH-003, TTH-013-OQ-009).
// CEP:WHY: Sema validates every declared type, name, and statement explicitly; no inference and no silent recovery (TTH-002 commitments 2 through 8).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/name_*/parse_reserved_construct diagnostics through the sink; a failed check returns false and blocks lowering.
// CEP:ASSUMES: the AST comes from the parser without fatal errors; the state object lives in the caller's arena; canonical types are deduplicated so identity is pointer equality.
// CEP:COST: O(AST nodes) per pass; canonical-type dedup is O(n) per new type bounded by the instantiation budget; vectors bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp; conformance tests SYN-001 through SYN-003.

// CEP:NOTE: the public checker contract anchors the model types used by the split units.
#include "tether/sema/multifile.hpp"
#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"

namespace tether::sema {

namespace {

// CEP:WHAT: Declared primitive bit widths of the kind groups (TTH-003 section 4).
// CEP:WHY: Literal range and shift rules read the widths by name, not raw magnitudes.
constexpr std::uint8_t k_eight_bit_width = 8U;
constexpr std::uint8_t k_sixteen_bit_width = 16U;
constexpr std::uint8_t k_thirty_two_bit_width = 32U;
constexpr std::uint8_t k_sixty_four_bit_width = 64U;

}

// CEP:WHAT: Defines the declared primitive bit widths.
// CEP:WHY: Literal range checks and shift semantics need exact widths (TTH-003 section 4).
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown kinds report zero width.
// CEP:ASSUMES: kind fits the TypeKind enumeration.
// CEP:COST: O(1).
// CEP:EVIDENCE: literal range tests.
// CEP:ID: SEMA-110
auto bit_width(TypeKind kind) noexcept -> std::uint8_t {
    switch (kind) {
    case TypeKind::i8:
    case TypeKind::u8:
    case TypeKind::bool_:
        return k_eight_bit_width;
    case TypeKind::i16:
    case TypeKind::u16:
        return k_sixteen_bit_width;
    case TypeKind::i32:
    case TypeKind::u32:
    case TypeKind::f32:
    case TypeKind::char_:
        return k_thirty_two_bit_width;
    case TypeKind::i64:
    case TypeKind::u64:
    case TypeKind::isize:
    case TypeKind::usize:
    case TypeKind::f64:
        return k_sixty_four_bit_width;
    default:
        return 0U;
    }
}

// CEP:WHAT: Reports whether a kind is a signed integer.
// CEP:WHY: Signedness decides conversion legality and literal ranges.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: conversion tests.
auto is_signed_integer(TypeKind kind) noexcept -> bool {
    switch (kind) {
    case TypeKind::i8:
    case TypeKind::i16:
    case TypeKind::i32:
    case TypeKind::i64:
    case TypeKind::isize:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Reports whether a kind is any integer.
// CEP:WHY: Checked arithmetic and range patterns apply to integers only.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: arithmetic effect tests.
// CEP:ID: SEMA-111
auto is_integer(TypeKind kind) noexcept -> bool {
    switch (kind) {
    case TypeKind::i8:
    case TypeKind::i16:
    case TypeKind::i32:
    case TypeKind::i64:
    case TypeKind::isize:
    case TypeKind::u8:
    case TypeKind::u16:
    case TypeKind::u32:
    case TypeKind::u64:
    case TypeKind::usize:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Reports whether a kind is floating point.
// CEP:WHY: Floats follow IEEE semantics and never require the panic effect.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: arithmetic effect tests.
auto is_floating(TypeKind kind) noexcept -> bool {
    return kind == TypeKind::f32 || kind == TypeKind::f64;
}

// CEP:WHAT: Reports whether a kind is trivially copyable without declaration tables.
// CEP:WHY: Copy obligations and pattern binding decisions need a fast conservative answer.
// CEP:STATUS: complete
// CEP:FAILURE: none; aggregates and slices report false conservatively.
// CEP:ASSUMES: nominal copyability is refined by declaration attributes at the call sites that need it.
// CEP:COST: O(1).
// CEP:EVIDENCE: copy and destruction tests.
// CEP:ID: SEMA-112
auto is_trivially_copyable(TypeKind kind) noexcept -> bool {
    switch (kind) {
    case TypeKind::unit:
    case TypeKind::never:
    case TypeKind::bool_:
    case TypeKind::char_:
    case TypeKind::i8:
    case TypeKind::i16:
    case TypeKind::i32:
    case TypeKind::i64:
    case TypeKind::isize:
    case TypeKind::u8:
    case TypeKind::u16:
    case TypeKind::u32:
    case TypeKind::u64:
    case TypeKind::usize:
    case TypeKind::f32:
    case TypeKind::f64:
    case TypeKind::ref_shared:
    case TypeKind::ref_mut:
    case TypeKind::raw_ptr:
    case TypeKind::fn_ptr:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Pushes an empty lexical scope onto the scope stack.
// CEP:WHY: Nested blocks and function bodies isolate their bindings.
// CEP:STATUS: complete
// CEP:FAILURE: none; scope depth is bounded by the parse depth limit.
// CEP:ASSUMES: called once per entered block.
// CEP:COST: O(1) amortized vector push.
// CEP:EVIDENCE: shadowing tests.
auto push_scope(TypeCheckState& state) noexcept -> void {
    state.scopes.emplace_back();
}

// CEP:WHAT: Pops the innermost lexical scope.
// CEP:WHY: Bindings must not survive their block.
// CEP:STATUS: complete
// CEP:FAILURE: none; popping an empty stack is a caller contract violation and is ignored.
// CEP:ASSUMES: called once per exited block.
// CEP:COST: O(1).
// CEP:EVIDENCE: shadowing tests.
auto pop_scope(TypeCheckState& state) noexcept -> void {
    if (!state.scopes.empty()) {
        state.scopes.pop_back();
    }
}

// CEP:WHAT: Registers a local binding and rejects shadowing against every visible name.
// CEP:WHY: Shadowing is prohibited anywhere in 0.1, including nested blocks and patterns (TTH-016-OQ-038).
// CEP:STATUS: complete
// CEP:FAILURE: emits shadowing when the name is already visible; the binding is still registered to avoid cascades.
// CEP:ASSUMES: names are unique per function because shadowing is rejected.
// CEP:COST: O(visible bindings) linear scan; bounded by the function size.
// CEP:EVIDENCE: shadowing unit tests.
// CEP:ID: SEMA-113
auto register_binding(TypeCheckState& state, std::uint32_t name_id, Type* type, bool is_mut,
                      const core::SourceRange& range) noexcept -> bool {
    bool shadowed = false;
    for (const std::uint32_t module_name : state.module_names) {
        if (module_name == name_id) {
            shadowed = true;
        }
    }
    for (const Scope& scope : state.scopes) {
        for (const LocalBinding& binding : scope.bindings) {
            if (binding.name_id == name_id) {
                shadowed = true;
            }
        }
    }
    if (shadowed) {
        emit_diag(state, core::DiagId::shadowing, range);
    }
    LocalBinding binding{};
    binding.name_id = name_id;
    binding.type = type;
    binding.is_mut = is_mut;
    state.scopes.back().bindings.push_back(binding);
    return shadowed;
}

// CEP:WHAT: Finds the innermost binding for a name.
// CEP:WHY: Identifier typing resolves innermost-first.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when the name is not a local.
// CEP:ASSUMES: scopes are pushed and popped in pairs.
// CEP:COST: O(bindings) linear scan, innermost scope first.
// CEP:EVIDENCE: name resolution tests.
auto lookup_binding(TypeCheckState& state, std::uint32_t name_id) noexcept -> const LocalBinding* {
    for (auto scope_it = state.scopes.rbegin(); scope_it != state.scopes.rend(); ++scope_it) {
        for (const LocalBinding& binding : scope_it->bindings) {
            if (binding.name_id == name_id) {
                return &binding;
            }
        }
    }
    return nullptr;
}

// CEP:WHAT: Typechecks the payload expressions of one function's contract clauses (TTH-006 section 4.3).
// CEP:WHY: Contracts must carry one defined meaning whether or not proof is enabled: the shared expression checker gives requires, ensures, and decreases payloads the single reading the verification engine later encodes.
// CEP:STATUS: complete
// CEP:FAILURE: a payload that fails expression checking inherits those diagnostics; a payload whose type is not bool emits verify_contract_not_bool.
// CEP:ASSUMES: parameter bindings are already registered in the current scope; the return type is canonical; an ensures payload binds the seeded result name only when no parameter shadows it.
// CEP:COST: O(payload expressions).
// CEP:EVIDENCE: the contract payload cases of the sema and verification unit tests.
// CEP:ID: SEMA-114
auto check_contract_payloads(TypeCheckState& state, const ast::FnDecl& decl,
                             Type* return_type) noexcept -> void {
    if (decl.contract_count == 0U || decl.contracts == nullptr) {
        return;
    }
    const Type* bool_type = primitive_scalar(state, TypeKind::bool_);
    for (std::uint32_t index = 0U; index < decl.contract_count; index += 1U) {
        const ast::ContractClause* clause = decl.contracts[index];
        if (clause == nullptr || clause->payload == nullptr) {
            continue;
        }
        const bool is_ensures = clause->kind_id == builtin::kContractEnsures;
        const bool result_bound = is_ensures && return_type != nullptr
            && lookup_binding(state, builtin::kValueResult) == nullptr;
        if (result_bound) {
            push_scope(state);
            static_cast<void>(register_binding(state, builtin::kValueResult, return_type,
                                               false, clause->range));
        }
        const bool is_measure = clause->kind_id == builtin::kContractDecreases;
        const Type* payload_type = check_expression(state, *clause->payload,
                                                    is_measure ? nullptr : bool_type);
        if (result_bound) {
            pop_scope(state);
        }
        if (payload_type == nullptr
            || (is_measure ? payload_type->kind == TypeKind::bool_
                           : payload_type->kind != TypeKind::bool_)) {
            emit_diag(state, core::DiagId::verify_contract_not_bool, clause->payload->range);
        }
    }
}

// CEP:WHAT: Checks a function body against its registered signature.
// CEP:WHY: Phase two runs only after every signature is registered, so calls resolve completely.
// CEP:STATUS: complete
// CEP:FAILURE: emits body diagnostics; unsafe functions enter the authority context of their declaration.
// CEP:ASSUMES: the FunctionInfo for the declaration was appended in phase one.
// CEP:COST: O(body nodes).
// CEP:EVIDENCE: all body-level unit tests.
// CEP:ID: SEMA-106
auto check_function_body(TypeCheckState& state, const FunctionInfo& info) noexcept -> void {
    const ast::FnDecl* decl = info.decl;
    if (decl == nullptr || decl->body == nullptr) {
        return;
    }
    const std::vector<GenericParamInfo> saved = state.generic_params;
    state.generic_params.clear();
    for (std::uint32_t index = 0U; index < decl->generic_count; index += 1U) {
        const ast::GenericParam* param = decl->generics[index];
        if (param != nullptr) {
            state.generic_params.push_back(GenericParamInfo{param->name_id, param->is_const});
        }
    }
    state.current_function = &info;
    state.unsafe_context = 0U;
    if (decl->is_unsafe) {
        state.unsafe_context = builtin::kEffectBareUnsafeBit | info.authorities_mask;
    }
    state.loop_depth = 0U;
    push_scope(state);
    for (std::uint32_t index = 0U; index < decl->param_count; index += 1U) {
        const ast::Param* param = decl->params[index];
        if (param == nullptr || param->is_self) {
            continue;
        }
        Type* param_type = state.error_type;
        if (param->type != nullptr) {
            param_type = canonical_type(state, *param->type);
        }
        static_cast<void>(register_binding(state, param->name_id, param_type, param->is_mut, param->range));
    }
    check_contract_payloads(state, *decl, info.return_type);
    check_block(state, *decl->body, info.return_type);
    pop_scope(state);
    state.generic_params = saved;
    state.current_function = nullptr;
    state.unsafe_context = 0U;
}

namespace {

// CEP:WHAT: Marks every struct targeted by a Drop impl as destructor-bearing.
// CEP:WHY: Partial moves from destructor-bearing aggregates are prohibited (TTH-016-OQ-036); the borrow checker reads this flag.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: impls were registered before the pass runs.
// CEP:COST: O(impls) plus table lookups.
// CEP:EVIDENCE: partial move tests.
auto mark_destructor_structs(TypeCheckState& state) noexcept -> void {
    for (const ImplInfo& impl : state.impls) {
        if (!impl.has_trait || impl.trait_name_id != builtin::kTraitDrop || impl.target == nullptr) {
            continue;
        }
        StructInfo* target = struct_by_name(state, impl.target->name_id);
        if (target != nullptr) {
            target->has_destructor = true;
        }
    }
}

// CEP:WHAT: Returns the attribute list owned by a top-level declaration node.
// CEP:WHY: Declaration walkers share one attribute dispatch instead of per-kind casts at each call site.
// CEP:STATUS: complete
// CEP:FAILURE: returns an empty list for non-declaration nodes; the caller checks the node kind first.
// CEP:ASSUMES: node is a valid declaration or module item allocated by the parser.
// CEP:COST: one switch; no allocation.
// CEP:EVIDENCE: exercised by every declaration walk in the unit suite.
auto attributes_of(const ast::Node* item) noexcept -> const ast::AttributeList& {
    static const ast::AttributeList empty{};
    if (item == nullptr) {
        return empty;
    }
    switch (item->kind) {
    case ast::NodeKind::function_decl:
        return static_cast<const ast::FnDecl*>(item)->attributes;
    case ast::NodeKind::struct_decl:
        return static_cast<const ast::StructDecl*>(item)->attributes;
    case ast::NodeKind::enum_decl:
        return static_cast<const ast::EnumDecl*>(item)->attributes;
    case ast::NodeKind::union_decl:
        return static_cast<const ast::UnionDecl*>(item)->attributes;
    case ast::NodeKind::trait_decl:
        return static_cast<const ast::TraitDecl*>(item)->attributes;
    case ast::NodeKind::impl_decl:
        return static_cast<const ast::ImplDecl*>(item)->attributes;
    case ast::NodeKind::type_alias:
        return static_cast<const ast::TypeAliasDecl*>(item)->attributes;
    case ast::NodeKind::mod_decl:
        return static_cast<const ast::ModDecl*>(item)->attributes;
    case ast::NodeKind::use_decl:
        return static_cast<const ast::UseDecl*>(item)->attributes;
    case ast::NodeKind::let_stmt:
        return static_cast<const ast::VarDecl*>(item)->attributes;
    default:
        return empty;
    }
}

// CEP:WHAT: Scans declaration attributes and rejects the reserved #[path] attribute.
// CEP:WHY: Arbitrary module paths are prohibited in 0.1 (TTH-013-OQ-003).
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct.
// CEP:ASSUMES: attributes arrive from the parser verbatim.
// CEP:COST: O(attributes).
// CEP:EVIDENCE: reserved construct tests.
auto check_attributes(TypeCheckState& state, const ast::AttributeList& attributes) noexcept -> void {
    for (std::uint32_t index = 0U; index < attributes.count; index += 1U) {
        const ast::Attribute* attribute = attributes.items[index];
        if (attribute != nullptr && attribute->name_id == builtin::kReservedPathAttr) {
            emit_diag(state, core::DiagId::parse_reserved_construct, attribute->range);
        }
    }
}

}

// CEP:WHAT: Dispatches one module item to its registration routine, tracking module nesting depth for visibility.
// CEP:WHY: Phase one walks every item exactly once in source order for deterministic diagnostics.
// CEP:STATUS: complete
// CEP:FAILURE: unknown item kinds are ignored; wildcard imports are rejected as reserved.
// CEP:ASSUMES: items are arena-allocated declaration nodes.
// CEP:COST: O(item size).
// CEP:EVIDENCE: module walk tests.
// CEP:ID: SEMA-109
auto register_module_item(TypeCheckState& state, const ast::Node& item) noexcept -> void {
    switch (item.kind) {
    case ast::NodeKind::struct_decl:
        register_struct_declaration(state, static_cast<const ast::StructDecl&>(item));
        return;
    case ast::NodeKind::enum_decl:
        register_enum_declaration(state, static_cast<const ast::EnumDecl&>(item));
        return;
    case ast::NodeKind::union_decl:
        register_union_declaration(state, static_cast<const ast::UnionDecl&>(item));
        return;
    case ast::NodeKind::trait_decl:
        register_trait_declaration(state, static_cast<const ast::TraitDecl&>(item));
        return;
    case ast::NodeKind::impl_decl:
        register_impl_declaration(state, static_cast<const ast::ImplDecl&>(item));
        return;
    case ast::NodeKind::function_decl:
        register_function_declaration(state, static_cast<const ast::FnDecl&>(item), true);
        return;
    case ast::NodeKind::type_alias:
        register_alias_declaration(state, static_cast<const ast::TypeAliasDecl&>(item));
        return;
    case ast::NodeKind::var_decl:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl:
        register_global_value(state, static_cast<const ast::VarDecl&>(item));
        return;
    case ast::NodeKind::mod_decl: {
        const ast::ModDecl& mod = static_cast<const ast::ModDecl&>(item);
        state.module_depth += 1U;
        for (std::uint32_t index = 0U; index < mod.item_count; index += 1U) {
            if (mod.items != nullptr && mod.items[index] != nullptr) {
                register_module_item(state, *mod.items[index]);
            }
        }
        state.module_depth -= 1U;
        return;
    }
    case ast::NodeKind::use_decl: {
        const ast::UseDecl& use = static_cast<const ast::UseDecl&>(item);
        if (use.path_id == builtin::kReservedWildcardImport) {
            emit_diag(state, core::DiagId::parse_reserved_construct, use.range);
        }
        return;
    }
    case ast::NodeKind::module: {
        const ast::Module& module = static_cast<const ast::Module&>(item);
        for (std::uint32_t index = 0U; index < module.item_count; index += 1U) {
            if (module.items != nullptr && module.items[index] != nullptr) {
                register_module_item(state, *module.items[index]);
            }
        }
        return;
    }
    default:
        return;
    }
}

// CEP:WHAT: Runs both resolution phases, fills the checked program model, and reports success.
// CEP:WHY: Phase one registers declarations; phase two checks bodies; the model feeds the borrow checker and TIR builder.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any error was emitted; arena exhaustion reports driver_capacity_exceeded.
// CEP:ASSUMES: the module outlives the model; check() may be called again with a fresh module on the same arena.
// CEP:COST: O(AST nodes) overall; model allocation is one arena block.
// CEP:EVIDENCE: the full typecheck unit suite.
// CEP:ID: SEMA-107
auto run_type_check(TypeCheckState& state, std::span<ast::Module* const> modules,
                    CheckedProgram& model) noexcept -> bool {
    const ast::Module& first = *modules.front();
    state.error_type = state.arena->make<Type>();
    state.unit_type = state.arena->make<Type>();
    if (state.error_type == nullptr || state.unit_type == nullptr) {
        emit_diag(state, core::DiagId::driver_capacity_exceeded, first.range);
        return false;
    }
    state.error_type->kind = TypeKind::error;
    state.unit_type->kind = TypeKind::unit;
    state.canonical_types.push_back(state.error_type);
    state.canonical_types.push_back(state.unit_type);
    // Phase one registers every file in import-dependency order so signatures,
    // field types, and global initializers see the modules they import; file
    // ids stay the input positions for diagnostics and visibility gates.
    for (const std::uint32_t file_id : state.cross_file->check_order()) {
        ast::Module& module = *modules[file_id];
        state.current_file_id = file_id;
        for (std::uint32_t index = 0U; index < module.item_count; index += 1U) {
            if (module.items != nullptr && module.items[index] != nullptr) {
                check_attributes(state, attributes_of(module.items[index]));
                register_module_item(state, *module.items[index]);
            }
        }
    }
    mark_destructor_structs(state);
    for (const FunctionInfo& info : state.functions) {
        state.current_file_id = info.file_id;
        check_function_body(state, info);
    }
    const std::size_t function_count = state.functions.size();
    auto* functions = static_cast<FunctionModel*>(state.arena->allocate(
        function_count * sizeof(FunctionModel), alignof(FunctionModel)));
    if (functions == nullptr && function_count != 0U) {
        emit_diag(state, core::DiagId::driver_capacity_exceeded, first.range);
        return false;
    }
    for (std::size_t index = 0U; index < function_count; index += 1U) {
        functions[index].name_id = state.functions[index].name_id;
        functions[index].decl = state.functions[index].decl;
        functions[index].return_type = state.functions[index].return_type;
        functions[index].effects_mask = state.functions[index].effects_mask;
        functions[index].unsafe_authorities_mask = state.functions[index].authorities_mask;
    }
    model.module = modules.front();
    model.functions = functions;
    model.function_count = static_cast<std::uint32_t>(function_count);
    return state.errors == 0U;
}

// CEP:WHAT: Constructs the checker against the caller-owned arena and diagnostic sink.
// CEP:STATUS: complete
// CEP:FAILURE: none; the constructor stores pointers only.
// CEP:ASSUMES: arena and sink outlive the checker instance.
// CEP:COST: constant.
// CEP:EVIDENCE: typecheck unit suite.
TypeChecker::TypeChecker(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink) {}

// CEP:WHAT: Runs both resolution phases and fills the checked-program model for lowering.
// CEP:WHY: The driver calls exactly this entry; a nonzero error count blocks borrow analysis and TIR construction.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when diagnostics were emitted; no partial model escapes on failure.
// CEP:ASSUMES: the module was produced by the parser; the arena outlives the returned model.
// CEP:COST: O(AST nodes).
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.
auto TypeChecker::check(tether::ast::Module& module) noexcept -> bool {
    tether::ast::Module* single[] = {&module};
    return check(std::span<tether::ast::Module* const>(single, 1U));
}

// CEP:ID: SEMA-110
// CEP:WHAT: Runs both resolution phases over a multi-file program: the CrossFileModel validates headers and orders files by import dependencies before registration.
// CEP:WHY: Cross-file references are only sound after import validation and dependency-ordered registration; one shared name space with per-file visibility gates enforces TTH-002 section 2.3.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when header validation, registration, or body checking emitted any error; no partial model escapes on failure.
// CEP:ASSUMES: every module was parsed over one shared interner; the modules outlive the model.
// CEP:COST: O(AST nodes) plus O(files^2) header validation.
// CEP:EVIDENCE: tests/unit/sema/multifile_test.cpp.
auto TypeChecker::check(std::span<tether::ast::Module* const> modules) noexcept -> bool {
    if (modules.empty()) {
        return false;
    }
    TypeCheckState state{};
    state.arena = arena_;
    state.sink = sink_;
    const std::uint32_t header_errors_before = sink_->error_count();
    const CrossFileModel cross_file = CrossFileModel::build(modules, *sink_);
    state.cross_file = &cross_file;
    const bool ok = run_type_check(state, modules, model_);
    errors_ = state.errors;
    instantiation_count_ = state.instantiations;
    // Header validation diagnostics are direct sink records; the check fails
    // when either phase emitted an error.
    return ok && sink_->error_count() == header_errors_before;
}

// CEP:WHAT: Returns the checked-program model produced by the last check invocation.
// CEP:STATUS: complete
// CEP:FAILURE: none; the model stays valid until the next check() on the same checker.
// CEP:ASSUMES: called after check(); the arena outlives the model.
// CEP:COST: constant.
// CEP:EVIDENCE: the TIR builder consumes result() at lowering.
auto TypeChecker::result() const noexcept -> const CheckedProgram& {
    return model_;
}

// CEP:WHAT: Returns the number of error diagnostics emitted by the last check invocation.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: called after check().
// CEP:COST: constant.
// CEP:EVIDENCE: driver exit-code decisions.
auto TypeChecker::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}

// CEP:ID: SEMA-108
