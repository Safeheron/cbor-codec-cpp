#!/bin/sh
# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# Shows how the files in this directory differ from the unmodified upstream tree they were
# generated from (README.md, "Reviewing"). For reading; check.sh is the check that fails.
#
#   sh third_party/tinycbor/diff.sh [--words] <upstream tree> [file...]
#
# Default: what differs besides the rename. Each generated file has the prefixes undone and is
# compared with its upstream file; for v7.0 only the generated-file banners and the two version
# numbers filled into tinycbor-version.h remain.
# --words: every change in place, prefixes included, as git's word diff (needs git).
# file...: only these files, by name (e.g. cborparser.c); all of them by default.
#
# <upstream tree> is what `cmake -DTINYCBOR_UPSTREAM_DIR=<dir> -P update.cmake` leaves behind.
# Each generated file's upstream counterpart is src/<name>, or src/<name>.in for the two headers
# upstream's CMake generates, so no file list has to be kept in step with update.cmake.
set -eu

words=no
if [ "${1:-}" = --words ]; then
    words=yes
    shift
fi
here=$(cd "$(dirname "$0")" && pwd)
up=$(cd "${1:?usage: diff.sh [--words] <upstream tree> [file...]}" && pwd)
shift
[ -f "$up/src/cbor.h" ] || { echo "diff.sh: $up is not a TinyCBOR source tree" >&2; exit 1; }

# Undoes the rename rules (exact: the new prefixes never occur upstream; check.sh verifies it).
unrename() {
    sed -e 's/SFH_TINYCBOR_/TINYCBOR_/g' -e 's/SFH_CBOR_/CBOR_/g' \
        -e 's/SfhCbor/Cbor/g' -e 's/sfh_cbor_/cbor_/g' "$1"
}

for f in "$@"; do
    [ -e "$here/include/cbor-codec/tinycbor/$f" ] || [ -e "$here/src/$f" ] || [ "$f" = LICENSE ] ||
        { echo "diff.sh: $f is not one of the generated files" >&2; exit 1; }
done

for generated in "$here"/include/cbor-codec/tinycbor/* "$here"/src/* "$here/LICENSE"; do
    name=$(basename "$generated")
    if [ $# -gt 0 ]; then
        match=no
        for f in "$@"; do [ "$f" = "$name" ] && match=yes; done
        [ $match = yes ] || continue
    fi
    if [ "$name" = LICENSE ]; then
        upstream="$up/LICENSE"
    elif [ -f "$up/src/$name" ]; then
        upstream="$up/src/$name"
    else
        upstream="$up/src/$name.in"
    fi
    [ -f "$upstream" ] || { echo "diff.sh: no upstream file for $name" >&2; exit 1; }
    relative=${generated#"$here"/}
    # Both tools exit 1 when the files differ, which is expected here; more is an error.
    status=0
    if [ $words = yes ]; then
        git diff --no-index --word-diff=plain -- "$upstream" "$generated" || status=$?
    else
        unrename "$generated" | diff -u -L "upstream/${upstream#"$up"/}" \
            -L "third_party/tinycbor/$relative (prefixes undone)" "$upstream" - || status=$?
    fi
    [ $status -le 1 ] || exit $status
done
