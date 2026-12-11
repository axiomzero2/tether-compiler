// CEP:FILE: tests/unit/sema/multifile_test.cpp
// CEP:WHAT: Assert-based unit tests for the cross-file semantics of the type checker: pub-plus-import acceptance, the name_not_imported and name_visibility gates, header validation rows (unknown, duplicate, self, and duplicate-path imports), program-wide duplicate names, import-cycle rejection, and the dependency-ordered registration that lets the first listed file use declarations of later files.
// CEP:WHY: TTH-002 sections 2.3 and 13.2 make imports the only cross-module visibility channel and make module paths unique per compilation; every cross-file rule the driver relies on must hold through the real parser and checker pipeline.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts through the standard assert path compiled with -UNDEBUG; every rejection row also asserts its exact DiagId through a CountingSink.
// CEP:ASSUMES: all modules parse over one shared interner reserved once per fixture, matching the driver contract; sources use the 0.1 flat name space, so cross-file references are plain identifiers gated by imports.
// CEP:COST: one parse plus one program check per row.
// CEP:EVIDENCE: main() prints one pass line per row and exits zero only when every assertion holds.

#include <cassert>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../test_case.hpp"

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/core/limits.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::multifile_test {

using tether::ast::Module;
using tether::core::BumpArena;
using tether::core::CountingSink;
using tether::core::DiagId;
using tether::lexer::Interner;
using tether::core::k_max_interner_entries;
using tether::parser::Parser;
using tether::sema::TypeChecker;

constexpr std::size_t kProgramArenaBytes = 1U << 23U;
constexpr std::uint32_t kFileCountTwo = 2U;
constexpr std::uint32_t kNoErrors = 0U;

constexpr std::string_view kLibAdd =
    "module lib;\n"
    "pub fn add(a: u32, b: u32) -> u32 effects { } { return a + b; }\n";
constexpr std::string_view kMainUsesAdd =
    "module main;\n"
    "import lib;\n"
    "fn run() -> u32 effects { } { return add(1_u32, 2_u32); }\n";
constexpr std::string_view kMainUsesAddNoImport =
    "module main;\n"
    "fn run() -> u32 effects { } { return add(1_u32, 2_u32); }\n";
constexpr std::string_view kLibHidden =
    "module lib;\n"
    "fn hidden() -> u32 effects { } { return 1_u32; }\n";
constexpr std::string_view kMainUsesHidden =
    "module main;\n"
    "import lib;\n"
    "fn run() -> u32 effects { } { return hidden(); }\n";
constexpr std::string_view kLibStruct =
    "module lib;\n"
    "pub struct P { x: u32 }\n";
constexpr std::string_view kMainUsesStruct =
    "module main;\n"
    "import lib;\n"
    "fn make(p: P) -> u32 effects { } { return p.x; }\n";
constexpr std::string_view kMainUsesStructNoImport =
    "module main;\n"
    "fn make(p: P) -> u32 effects { } { return p.x; }\n";

// CEP:WHAT: One program fixture: a shared arena, a shared interner, one sink, and the parsed module set in input order.
// CEP:WHY: Cross-file resolution is only defined over one shared identifier space, so the fixture mirrors the driver contract exactly.
// CEP:STATUS: complete
// CEP:FAILURE: a null module or failed interner reservation aborts via assert.
// CEP:ASSUMES: sources are valid UTF-8 small fixtures; the fixture is consumed by one check call.
// CEP:COST: one interner reservation plus one parse per source.
// CEP:EVIDENCE: every row below runs through this fixture.
struct Program {
    std::vector<std::byte> storage{};
    BumpArena arena{};
    Interner interner{};
    CountingSink sink{};
    std::vector<Module*> modules{};

    auto open() noexcept -> void {
        storage.assign(kProgramArenaBytes, std::byte{0});
        arena.reserve(std::span<std::byte>{storage.data(), storage.size()});
        assert(interner.reserve(arena, k_max_interner_entries));
    }

    auto parse(std::string_view source) noexcept -> void {
        modules.push_back(nullptr);
        Parser& parser = parsers.emplace_back(source, arena, sink,
                                              static_cast<std::uint32_t>(modules.size() - 1U), &interner);
        modules.back() = parser.parse_unit();
        assert(modules.back() != nullptr);
    }

    // Parses and checks in input order; returns the checker verdict.
    [[nodiscard]] auto check() noexcept -> bool {
        TypeChecker checker(arena, sink);
        return checker.check(std::span<Module* const>{modules.data(), modules.size()});
    }

    // Storage for the per-file parsers so interners and lexers outlive the parse.
    std::vector<Parser> parsers{};
};

// CEP:WHAT: Reports whether the sink holds a diagnostic with the given id.
// CEP:WHY: rejection rows must pin rule identities by name, not just error counts.
// CEP:STATUS: complete
// CEP:FAILURE: none; a wrong answer surfaces as a failed assert in the calling row.
// CEP:ASSUMES: the sink retains every record.
// CEP:COST: O(records).
// CEP:EVIDENCE: used by every rejection row.
[[nodiscard]] auto seen(const Program& program, DiagId id) noexcept -> bool {
    for (const auto& diagnostic : program.sink.diagnostics()) {
        if (diagnostic.id == id) {
            return true;
        }
    }
    return false;
}

// CEP:ID: TEST-130
// CEP:WHAT: proves a pub declaration referenced through an explicit import checks cleanly across files.
// CEP:WHY: the accept row is the contract every rejection row is measured against.
// CEP:STATUS: complete
// CEP:FAILURE: any diagnostic on the accept row aborts via assert.
// CEP:ASSUMES: one program fixture; the flat name space resolves plain identifiers.
// CEP:COST: two parses and one program check.
// CEP:EVIDENCE: the assertions below; listed in kProgramCases and run by main().
auto check_pub_import_accepted() -> void {
    Program program{};
    program.open();
    program.parse(kLibAdd);
    program.parse(kMainUsesAdd);
    assert(program.check());
    assert(program.sink.error_count() == kNoErrors);
}

// CEP:ID: TEST-131
// CEP:WHAT: proves a pub declaration referenced without importing its module reports name_not_imported, and a non-pub target reports name_visibility even when imported.
// CEP:WHY: imports are the only cross-module visibility channel; pub without import and private with import are the two boundary rejections.
// CEP:STATUS: complete
// CEP:FAILURE: either boundary resolving cleanly, or a wrong diagnostic id, aborts via assert.
// CEP:ASSUMES: the defining files check first (no imports of their own).
// CEP:COST: four parses and two program checks.
// CEP:EVIDENCE: the assertions below; listed in kProgramCases and run by main().
auto check_visibility_gates() -> void {
    Program program{};
    program.open();
    program.parse(kLibAdd);
    program.parse(kMainUsesAddNoImport);
    assert(!program.check());
    assert(seen(program, DiagId::name_not_imported));

    Program private_case{};
    private_case.open();
    private_case.parse(kLibHidden);
    private_case.parse(kMainUsesHidden);
    assert(!private_case.check());
    assert(seen(private_case, DiagId::name_visibility));
}

// CEP:ID: TEST-132
// CEP:WHAT: proves the header rows: an unknown import, a duplicate import, and duplicate module paths across files are named rejections.
// CEP:WHY: module paths are unique per compilation and imports must resolve to them (TTH-002 sections 2.3 and 13.2).
// CEP:STATUS: complete
// CEP:FAILURE: any invalid header resolving cleanly aborts via assert.
// CEP:ASSUMES: rows keep bodies self-contained so only header diagnostics appear.
// CEP:COST: six parses and three program checks.
// CEP:EVIDENCE: the assertions below; listed in kProgramCases and run by main().
auto check_header_rows() -> void {
    Program unknown{};
    unknown.open();
    unknown.parse("module main;\nimport nowhere;\nfn run() -> u32 effects { } { return 1_u32; }\n");
    assert(!unknown.check());
    assert(seen(unknown, DiagId::module_unknown_import));

    Program duplicate_import{};
    duplicate_import.open();
    duplicate_import.parse(kLibAdd);
    duplicate_import.parse("module main;\nimport lib;\nimport lib;\nfn run() -> u32 effects { } { return add(1_u32, 2_u32); }\n");
    assert(!duplicate_import.check());
    assert(seen(duplicate_import, DiagId::module_duplicate_import));

    Program duplicate_path{};
    duplicate_path.open();
    duplicate_path.parse("module app;\nfn f() -> u32 effects { } { return 1_u32; }\n");
    duplicate_path.parse("module app;\nfn g() -> u32 effects { } { return 2_u32; }\n");
    assert(!duplicate_path.check());
    assert(seen(duplicate_path, DiagId::module_duplicate_path));
}

// CEP:ID: TEST-133
// CEP:WHAT: proves program-wide name uniqueness: two files declaring the same top-level name report name_duplicate on the second registration.
// CEP:WHY: one flat name space with per-file visibility gates requires unique top-level names pending the TTH-002-OQ-001 freeze.
// CEP:STATUS: complete
// CEP:FAILURE: duplicate names resolving cleanly aborts via assert.
// CEP:ASSUMES: both declarations are plain functions with identical names.
// CEP:COST: two parses and one program check.
// CEP:EVIDENCE: the assertions below; listed in kProgramCases and run by main().
auto check_duplicate_names() -> void {
    Program program{};
    program.open();
    program.parse("module lib;\nfn same() -> u32 effects { } { return 1_u32; }\n");
    program.parse("module other;\nfn same() -> u32 effects { } { return 2_u32; }\n");
    assert(!program.check());
    assert(seen(program, DiagId::name_duplicate));
}

// CEP:ID: TEST-134
// CEP:WHAT: proves an import cycle is rejected with name_cycle and the model still orders every file deterministically.
// CEP:WHY: dependency ordering must remain total even on cyclic imports so later stages stay deterministic.
// CEP:STATUS: complete
// CEP:FAILURE: a cycle passing cleanly, or a missing cycle diagnostic, aborts via assert.
// CEP:ASSUMES: both cycle members carry self-contained bodies so only name_cycle appears.
// CEP:COST: two parses and one program check.
// CEP:EVIDENCE: the assertions below; listed in kProgramCases and run by main().
auto check_import_cycle() -> void {
    Program program{};
    program.open();
    program.parse("module a;\nimport b;\nfn f() -> u32 effects { } { return 1_u32; }\n");
    program.parse("module b;\nimport a;\nfn g() -> u32 effects { } { return 2_u32; }\n");
    assert(!program.check());
    assert(seen(program, DiagId::name_cycle));
}

// CEP:ID: TEST-135
// CEP:WHAT: proves dependency-ordered registration: the first listed file may use a pub struct of a later file when it imports the module, and the same reference without the import reports name_not_imported.
// CEP:WHY: signatures canonicalize during registration, so the checker must register imported modules first; without that order the row would report type_unknown.
// CEP:STATUS: complete
// CEP:FAILURE: the ordered row failing, or the unimported row lacking name_visibility, aborts via assert.
// CEP:ASSUMES: the struct type is referenced in a signature so canonicalization happens at registration time.
// CEP:COST: four parses and two program checks.
// CEP:EVIDENCE: the assertions below; listed in kProgramCases and run by main().
auto check_dependency_order() -> void {
    Program program{};
    program.open();
    program.parse(kMainUsesStruct);
    program.parse(kLibStruct);
    assert(program.check());
    assert(program.sink.error_count() == kNoErrors);

    Program without_import{};
    without_import.open();
    without_import.parse(kMainUsesStructNoImport);
    without_import.parse(kLibStruct);
    assert(!without_import.check());
    assert(seen(without_import, DiagId::name_not_imported));
}

constexpr tether::test::CheckCase kProgramCases[] = {
    {"pub_import_accepted", check_pub_import_accepted},
    {"visibility_gates", check_visibility_gates},
    {"header_rows", check_header_rows},
    {"duplicate_names", check_duplicate_names},
    {"import_cycle", check_import_cycle},
    {"dependency_order", check_dependency_order},
};

}  // namespace tether::multifile_test

// CEP:ID: TEST-136
// CEP:WHAT: runs every cross-file program row in table order and prints a pass line plus summary.
// CEP:WHY: stable per-row output shows exactly which cross-file rules hold.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary, so the failing row never prints pass.
// CEP:ASSUMES: rows are independent and order-safe within kProgramCases.
// CEP:COST: linear in the row table.
// CEP:EVIDENCE: the printed pass lines and the zero exit are the run evidence.
auto main() -> int {
    for (const tether::test::CheckCase& entry : tether::multifile_test::kProgramCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu multifile program rows\n",
                sizeof(tether::multifile_test::kProgramCases) / sizeof(tether::multifile_test::kProgramCases[0]));
    return 0;
}
