#!/bin/bash
# Host test of the multi-network connect logic in wifi_manager.cpp
# (load_list_from_file / connect_best_of / wifi_manager_connect) and the
# wifi_manager_save_to_file() function.
# The block between the "MULTI-WIFI-BEGIN" and "MULTI-WIFI-END" markers
# is cut out of wifi_manager.cpp and compiled against small fakes of the
# scan / connect / SD card functions, so the decision logic (strongest
# first, fall back to the next one, give up after N tries) is checked
# without a board. Needs g++ and python3.
set -e
H=$(cd "$(dirname "$0")" && pwd)
W=$(cd "$H/../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
python3 - "$W/wifi_manager.cpp" "$OUT/block.inc" <<'PY'
import sys
src = open(sys.argv[1]).read()
a = src.index("/* MULTI-WIFI-BEGIN")
b = src.index("/* MULTI-WIFI-END")
open(sys.argv[2], "w").write(src[a:b])
# the save function is tested too (it is the code after this marker line)
c = src.index('extern "C" esp_err_t wifi_manager_save_to_file')
d = src.index('extern "C" wifi_state_t wifi_manager_get_state')
open(sys.argv[2] + ".save", "w").write(src[c:d])
PY
g++ -g -O0 -fsanitize=address,undefined -std=gnu++17 -Wall -Wextra \
    -I"$W/include" -I"$W/private_include" -I"$W/../../../linux/shim/include" -I"$OUT" -I"$H" \
    "$H/test.cpp" "$W/wifi_cfg.cpp" -o "$OUT/connect_test"
"$OUT/connect_test"
