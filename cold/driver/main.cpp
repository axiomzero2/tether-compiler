// CEP:FILE: cold/driver/main.cpp
// CEP:WHAT: CLI entry point: forwards arguments to the driver Invocation and maps the result to the process exit code.
// CEP:WHY: The process boundary is the only place exit codes translate; everything else stays testable through Invocation.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: returns the driver exit code; usage errors print the option summary.
// CEP:ASSUMES: argv points to the process command line.
// CEP:COST: constant beyond the pipeline.
// CEP:EVIDENCE: conformance usage and version cases.

#include <span>
#include <string_view>

#include "tether/driver/driver.hpp"

// CEP:WHAT: Parses the CLI arguments and maps the driver result to the process exit status.
// CEP:WHY: driver exit codes become the process exit status only here.
// CEP:STATUS: complete
// CEP:FAILURE: a usage parse prints the option summary and returns the parsed error code.
// CEP:ASSUMES: argv points to the process command line.
// CEP:COST: constant beyond the pipeline.
// CEP:EVIDENCE: conformance usage and version cases.
// CEP:ID: DRIVER-104
auto main(int argc, char** argv) -> int {
    const char** first = const_cast<const char**>(argv + 1);
    std::span<const char* const> arguments(first, static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    const std::expected<tether::driver::Options, tether::driver::ExitCode> parsed =
        tether::driver::Invocation::parse(arguments);
    if (!parsed.has_value()) {
        if (parsed.error() == tether::driver::ExitCode::usage) {
            std::fprintf(stderr, "usage: tetherc <input.tth> [more inputs...] [-o <output>] [--emit=ir|obj] "
                                 "[-O0|-O1|-O2|-O3|-Os|-Oz] [--stop-after=<stage>] [--no-verify]\n");
            std::fprintf(stderr, "       [--profile=A|B|C] [--emit=obligations] [--obligations=<dir>] [--obligation-verdicts=<file>]\n");
        }
        return static_cast<int>(parsed.error());
    }
    return static_cast<int>(tether::driver::Invocation::run(parsed.value()));
}
