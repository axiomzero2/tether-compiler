#!/bin/sh
# CEP:FILE: tools/cep_lint/build.sh
# CEP:WHAT: Builds cep_lint with the section 6.3 warning set, -Werror, and -fno-rtti into ./build (standards.md 50.6 item 1).
# CEP:WHY: The self-verification gate names this script as the canonical build entry.
# CEP:CLASS: CEP-2
# CEP:STATUS: complete
# CEP:FAILURE: exits nonzero when compilation or linking fails.
# CEP:ASSUMES: a C++26 compiler on PATH.
# CEP:COST: One compile of five translation units.
# CEP:EVIDENCE: the 50.6 gate commands run against its output.

set -e
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++26 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
    -Wold-style-cast -Woverloaded-virtual -Wformat=2 -Werror -fno-rtti \
    -I src src/main.cpp src/config.cpp src/json.cpp src/checks.cpp src/scan.cpp \
    src/waivers.cpp \
    -o build/cep_lint
echo "built build/cep_lint"
