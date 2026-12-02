#!/usr/bin/env sh
set -eu
cd "$(dirname "$0")/.."
cpp=android/app/src/main/cpp
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I "$cpp" \
  "$cpp/rainlight.cpp" tests/render_scene.cpp -o "$scratch/render_scene"
"$scratch/render_scene" android/app/src/main/assets/rainlight.rgba "${1:-$scratch/rainlight.ppm}"
