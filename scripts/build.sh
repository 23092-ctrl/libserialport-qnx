#!/usr/bin/env bash
# Fetches libserialport at the tested upstream commit, applies the QNX patch and cross-builds it
# for QNX 8.0 x86_64, with the library's examples and this repository's smoke test.
#
#   source ~/qnx800/qnxsdp-env.sh      # in bash
#   scripts/build.sh                    # output: build/qnx/
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
UPSTREAM=https://github.com/hpax/libserialport
COMMIT=54b4e74                          # tested upstream commit
SRC=$ROOT/build/libserialport
OUT=$ROOT/build/qnx
: "${QNX_TARGET:?source ~/qnx800/qnxsdp-env.sh first (in bash)}"

if [ ! -d "$SRC/.git" ]; then
	git clone -q "$UPSTREAM" "$SRC"
fi
git -C "$SRC" checkout -q --force "$COMMIT"
git -C "$SRC" clean -qfdx
git -C "$SRC" apply "$ROOT/patches/0001-qnx-8.0-support.patch"

cmake -S "$SRC" -B "$OUT" -DCMAKE_TOOLCHAIN_FILE="$ROOT/scripts/qnx-x86_64.cmake" \
	-DLIBSERIALPORT_BUILD_EXAMPLES=ON -DBUILD_TESTING=OFF > "$OUT.cmake.log"
cmake --build "$OUT" -j"$(nproc)"
qcc -Vgcc_ntox86_64 -std=c99 -D_QNX_SOURCE -Wall -Wextra -O2 -I"$SRC" -I"$OUT" \
	-o "$OUT/qnx_smoke" "$ROOT/test/qnx_smoke.c" "$OUT/libserialport.a"
qcc -Vgcc_ntox86_64 -std=c99 -D_QNX_SOURCE -Wall -Wextra -O2 -I"$SRC" -I"$OUT" \
	-o "$OUT/gps_monitor" "$ROOT/demo/gps_monitor.c" "$OUT/libserialport.a"
echo "Built for QNX in $OUT: libserialport.a, list_ports, port_info, send_receive, qnx_smoke, gps_monitor"
