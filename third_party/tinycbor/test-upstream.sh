#!/bin/sh
# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# Runs upstream TinyCBOR's own test suite on a copy of the upstream tree renamed by rename.cmake,
# after checking that the vendored files are exactly that copy's files (README.md, "Reviewing").
# The suite runs on the unmodified tree too, and both runs must report the same numbers.
#
#   sh third_party/tinycbor/test-upstream.sh <upstream tree>
#
# <upstream tree> is what `cmake -DTINYCBOR_UPSTREAM_DIR=<dir> -P update.cmake` leaves behind.
# Needs CMake, a C and C++ compiler, and Qt 6 (Core, Test): upstream's tests are Qt tests.
# Configurations: Debug, Release, and Debug with AddressSanitizer and UndefinedBehaviorSanitizer.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
up=$(cd "${1:?usage: test-upstream.sh <upstream tree>}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

fail() { echo "test-upstream.sh: FAIL: $*" >&2; exit 1; }
ok() { echo "test-upstream.sh: ok: $*"; }

# The renamed tree, renamed by the same rules as the vendored copy.
cp -R "$up" "$tmp/renamed"
cmake -DTREE="$tmp/renamed" -P "$here/rename.cmake"

# The vendored files are that tree's files, so the tests below test the code the library compiles.
for f in include/cbor-codec/tinycbor/cbor.h=src/cbor.h \
         src/cborencoder.c=src/cborencoder.c src/cborparser.c=src/cborparser.c \
         src/cborvalidation.c=src/cborvalidation.c src/cborinternal_p.h=src/cborinternal_p.h \
         src/cborinternalmacros_p.h=src/cborinternalmacros_p.h \
         src/compilersupport_p.h=src/compilersupport_p.h src/utf8_p.h=src/utf8_p.h; do
    tail -n +2 "$here/${f%%=*}" | cmp -s - "$tmp/renamed/${f#*=}" ||
        fail "${f%%=*} is not the renamed tree's ${f#*=}"
done
ok "the 8 vendored files are the renamed tree's files"

expected_tests="tst_c90 tst_cpp tst_encoder tst_parser tst_tojson"
san="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"

# Builds and runs one tree in one configuration; leaves "test totals" lines in $tmp/<name>.totals.
run_suite() {
    name=$1
    src=$2
    shift 2
    build="$tmp/build-$name"
    # Upstream's find_package(Qt6) is optional: without Qt the Qt tests are silently not built
    # and ctest still reports success. Make it required.
    cmake -S "$src" -B "$build" -DBUILD_TESTING=ON -DBUILD_TOOLS=OFF -DWITH_VALGRIND=OFF \
        -DCMAKE_REQUIRE_FIND_PACKAGE_Qt6=ON "$@" > "$build.log" 2>&1 ||
        { cat "$build.log" >&2; fail "$name: configure failed"; }
    cmake --build "$build" --parallel 4 >> "$build.log" 2>&1 ||
        { tail -n 30 "$build.log" >&2; fail "$name: build failed"; }
    registered=$(ctest --test-dir "$build" -N | sed -n 's/^ *Test *#[0-9]*: *//p' | sort | tr '\n' ' ')
    [ "$registered" = "$expected_tests " ] ||
        fail "$name: registered tests are '$registered', expected '$expected_tests'"
    ctest --test-dir "$build" --output-on-failure > "$build.ctest" 2>&1 ||
        { cat "$build.ctest" >&2; fail "$name: tests failed"; }
    : > "$tmp/$name.totals"
    for t in cpp encoder parser tojson; do
        # "Totals: 2506 passed, 0 failed, 0 skipped, 0 blacklisted, 121ms" without the time.
        totals=$("$build/tests/$t/tst_$t" 2>&1 | grep '^Totals:' | sed -E 's/, [0-9]+ms$//') ||
            fail "$name: tst_$t printed no totals"
        [ -n "$totals" ] || fail "$name: tst_$t printed no totals"
        echo "tst_$t $totals" >> "$tmp/$name.totals"
    done
}

for config in Debug Release Sanitizers; do
    case $config in
        Sanitizers) set -- -DCMAKE_BUILD_TYPE=Debug "-DCMAKE_C_FLAGS=$san" "-DCMAKE_CXX_FLAGS=$san" \
                        "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined" ;;
        *) set -- -DCMAKE_BUILD_TYPE=$config ;;
    esac
    run_suite "upstream-$config" "$up" "$@"
    run_suite "renamed-$config" "$tmp/renamed" "$@"
    # Same numbers as upstream, nothing failed, and the core suites ran something.
    diff "$tmp/upstream-$config.totals" "$tmp/renamed-$config.totals" >&2 ||
        fail "$config: renamed tree's results differ from upstream's"
    grep -v ' 0 failed,' "$tmp/renamed-$config.totals" >&2 && fail "$config: failures reported"
    for t in encoder parser tojson; do
        grep -q "^tst_$t Totals: [1-9][0-9]* passed" "$tmp/renamed-$config.totals" ||
            fail "$config: tst_$t passed nothing"
    done
    ok "$config: 5 tests registered and passed, same totals as upstream:"
    sed 's/^/    /' "$tmp/renamed-$config.totals"
done
