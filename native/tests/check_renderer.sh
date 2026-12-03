#!/usr/bin/env sh
set -eu
cd "$(dirname "$0")/.."
cpp=android/app/src/main/cpp
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
asset=android/app/src/main/assets/rainlight.rgba
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I "$cpp" \
  "$cpp/game.cpp" tests/gameplay.cpp -o "$scratch/gameplay"
"$scratch/gameplay" "$asset"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I "$cpp" \
  "$cpp/rainlight.cpp" "$cpp/game.cpp" tests/render_scene.cpp -o "$scratch/render_scene"
"$scratch/render_scene" "$asset" "${1:-$scratch/rainlight.ppm}"
if [ "${BENCHMARK:-0}" = 1 ]; then
  "${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I "$cpp" \
    "$cpp/rainlight.cpp" "$cpp/game.cpp" tests/bench_scene.cpp -o "$scratch/bench_scene"
  "$scratch/bench_scene" "$asset"
fi
