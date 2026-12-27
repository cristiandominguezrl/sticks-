#!/usr/bin/env bash
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$here/../../src" "$here/pearl_test.cpp" -o "$out/pearl"
"$out/pearl"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$here/../../src" "$here/wire_test.cpp" -o "$out/wire"
"$out/wire"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -I"$here/../../src" "$here/check_test.cpp" -o "$out/check"
"$out/check"
