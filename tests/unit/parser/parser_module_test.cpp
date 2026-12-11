// CEP:FILE: tests/unit/parser/parser_module_test.cpp
// CEP:WHAT: Standalone parser cases for the TTH-002 section 13.2 compilation-unit header: module and import declarations, their joined path text, file-identity stamping, and the fixed [module_declaration], { import_declaration }, { top_level_declaration } order.
// CEP:WHY: Multi-file compilation keys every cross-file rule on these header fields, so their shape, ordering, and file stamping are parse-contract rows of their own (TTH-002 sections 2.3 and 3.3).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts through the standard assert path compiled with -UNDEBUG.
// CEP:ASSUMES: the parser is constructed exactly once per fixture; the local Session fixture mirrors the shared one in parser_cases.hpp because these rows exercise the multi-file constructor overload the shared session does not carry.
// CEP:COST: one small-fixture parse per assertion group.
// CEP:EVIDENCE: the assertions below; listed in kModuleCases and run by main().

#include <cassert>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "../test_case.hpp"

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/parser/parser.hpp"

namespace tether::parser_module_test {

using tether::ast::Module;
using tether::core::BumpArena;
using tether::core::CountingSink;
using tether::core::DiagId;
using tether::parser::Parser;

// Named constants for the module-header rows (sanctioned literal rule).
constexpr std::size_t kSessionArenaBytes = 1U << 23U;
constexpr std::uint32_t kImportCountTwo = 2U;
constexpr std::uint32_t kImportCountZero = 0U;
constexpr std::uint32_t kModuleFileStamp = 5U;
constexpr std::uint32_t kItemCountOne = 1U;
constexpr std::uint32_t kItemCountTwo = 2U;

// Local fixture: one arena, one sink, one optional parser. The parser is
// constructed per case so both the owning and the file-stamped constructor
// overloads are reachable from the same fixture shape.
struct Session {
    std::vector<std::byte> storage{};
    BumpArena arena{};
    CountingSink sink{};
    std::optional<Parser> parser{};

    auto open() noexcept -> void {
        storage.assign(kSessionArenaBytes, std::byte{0});
        arena.reserve(std::span<std::byte>{storage.data(), storage.size()});
    }

    [[nodiscard]] auto parse(std::string_view source) noexcept -> Module* {
        parser.emplace(source, arena, sink);
        return parser->parse_unit();
    }
};

// CEP:ID: TEST-118
// CEP:WHAT: proves the unit header shape: module and import declarations land in the Module header fields with exact joined path text, and a headerless unit keeps zero paths.
// CEP:WHY: cross-file resolution keys on module_path_id and the imports array; their text fidelity is the parse contract (TTH-002 section 13.2).
// CEP:STATUS: complete
// CEP:FAILURE: a lost path id, wrong joined text, or a smuggled header form aborts via assert.
// CEP:ASSUMES: one parse per session; the parser interner resolves path text for exact-text checks.
// CEP:COST: three small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kModuleCases and run by main().
auto check_module_header_forms() -> void {
    Session session{};
    session.open();
    Module* module = session.parse("module app::core;\nfn f() -> u32 effects { panic } { }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(module->module_path_id != 0U);
    assert(session.parser->interner().view(module->module_path_id) == "app::core");
    assert(module->import_count == kImportCountZero && module->imports == nullptr);
    assert(module->item_count == kItemCountOne);

    Session with_imports{};
    with_imports.open();
    Module* imported = with_imports.parse(
        "module app;\nimport lib::math;\nimport lib::io;\nfn f() -> u32 effects { panic } { }");
    assert(imported != nullptr && with_imports.sink.error_count() == 0U);
    assert(imported->import_count == kImportCountTwo && imported->imports != nullptr);
    assert(with_imports.parser->interner().view(imported->imports[0U]->path_id) == "lib::math");
    assert(with_imports.parser->interner().view(imported->imports[1U]->path_id) == "lib::io");
    assert(imported->item_count == kItemCountOne);

    Session plain{};
    plain.open();
    Module* headerless = plain.parse("fn f() -> u32 effects { panic } { }");
    assert(headerless != nullptr && plain.sink.error_count() == 0U);
    assert(headerless->module_path_id == 0U && headerless->import_count == kImportCountZero);
}

// CEP:ID: TEST-119
// CEP:WHAT: proves TTH-002 section 3.3 file identity: a parser constructed with a file id stamps that id into header and item positions.
// CEP:WHY: multi-file diagnostics must attribute every record to its source file, and positions are the only carrier.
// CEP:STATUS: complete
// CEP:FAILURE: a zero or missing file stamp aborts via assert.
// CEP:ASSUMES: the file-stamped constructor overload forwards the id to the lexer cursor.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kModuleCases and run by main().
auto check_file_identity_stamping() -> void {
    Session session{};
    session.open();
    session.parser.emplace("module m;\nfn f() -> u32 effects { panic } { }", session.arena, session.sink,
                           kModuleFileStamp, nullptr);
    Module* module = session.parser->parse_unit();
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(module->module_range.begin.file == kModuleFileStamp);
    assert(module->items != nullptr && module->items[0U]->range.begin.file == kModuleFileStamp);
}

// CEP:ID: TEST-120
// CEP:WHAT: proves the unit order rules: a second module declaration, a module or import after items, and the import wildcard are named rejections, and late import recovery never reaches the header arrays.
// CEP:WHY: the compilation-unit grammar fixes [module_declaration], { import_declaration }, { top_level_declaration }; late or repeated header forms must be rejected by name.
// CEP:STATUS: complete
// CEP:FAILURE: any late or repeated header form parsing cleanly, or a recovered import reaching the imports array, aborts via assert.
// CEP:ASSUMES: rejection rows assert exact diagnostic identity and count.
// CEP:COST: six small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kModuleCases and run by main().
auto check_module_header_order_rejections() -> void {
    {
        Session session{};
        session.open();
        (void)session.parse("module app::core;\nmodule other;\nfn f() -> u32 effects { panic } { }");
        assert(session.sink.error_count() == 1U);
        assert(session.sink.diagnostics()[0U].id == DiagId::parse_module_not_first);
    }
    {
        Session session{};
        session.open();
        (void)session.parse("fn f() -> u32 effects { panic } { }\nmodule m;\n");
        assert(session.sink.error_count() == 1U);
        assert(session.sink.diagnostics()[0U].id == DiagId::parse_module_not_first);
    }
    {
        Session session{};
        session.open();
        Module* module = session.parse("fn f() -> u32 effects { panic } { }\nimport lib;\nfn g() -> u32 effects { panic } { }");
        assert(module != nullptr);
        assert(session.sink.error_count() == 1U);
        assert(session.sink.diagnostics()[0U].id == DiagId::parse_import_not_first);
        assert(module->import_count == kImportCountZero && module->item_count == kItemCountTwo);
    }
    {
        Session session{};
        session.open();
        (void)session.parse("module app;\nimport lib::*;\nfn f() -> u32 effects { panic } { }");
        assert(session.sink.error_count() == 1U);
        assert(session.sink.diagnostics()[0U].id == DiagId::parse_reserved_construct);
    }
    {
        Session session{};
        session.open();
        (void)session.parse("module app;\nimport lib\nfn f() -> u32 effects { panic } { }");
        bool missing_semicolon = false;
        for (const auto& diagnostic : session.sink.diagnostics()) {
            if (diagnostic.id == DiagId::parse_missing_semicolon) {
                missing_semicolon = true;
            }
        }
        assert(missing_semicolon);
    }
}

constexpr tether::test::CheckCase kModuleCases[] = {
    {"module_header_forms", check_module_header_forms},
    {"file_identity_stamping", check_file_identity_stamping},
    {"module_header_order_rejections", check_module_header_order_rejections},
};

}  // namespace tether::parser_module_test

// CEP:ID: TEST-121
// CEP:WHAT: runs every module-header parser case in table order and prints a pass line plus summary.
// CEP:WHY: stable per-case output shows exactly which conformance rows hold.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary, so the failing case never prints pass.
// CEP:ASSUMES: cases are independent and order-safe within kModuleCases.
// CEP:COST: linear in the case table; each case is a small-fixture parse.
// CEP:EVIDENCE: the printed pass lines and the zero exit are the run evidence.
auto main() -> int {
    for (const tether::test::CheckCase& entry : tether::parser_module_test::kModuleCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu module-header parser cases\n",
                sizeof(tether::parser_module_test::kModuleCases) / sizeof(tether::parser_module_test::kModuleCases[0]));
    return 0;
}
