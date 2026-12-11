#!/bin/bash
# Host test of the wifi.cfg parser (wifi_cfg.cpp). Needs g++.
#
#   ./run.sh            build into ./out and run
set -e
H=$(cd "$(dirname "$0")" && pwd)
W=$(cd "$H/../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
g++ -g -O0 -fsanitize=address,undefined -std=gnu++17 -Wall -Wextra \
    -I"$W/private_include" "$W/wifi_cfg.cpp" "$H/test.cpp" -o "$OUT/wifi_cfg_test"
"$OUT/wifi_cfg_test"
