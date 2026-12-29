#!/usr/bin/env bash
# When a stick that lost its router starts its radio again (src/linkguard.h), checked on the computer.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$here/../../src" "$here/link_test.cpp" -o "$out/link"
"$out/link"
