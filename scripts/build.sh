#!/usr/bin/env bash
# Fetches libserialport at the tested upstream commit, applies the QNX patch and cross-builds it
# for QNX 8.0 x86_64, with the library's examples, upstream's unit tests and this repository's
# smoke test and demo. It also cross-builds everything for aarch64le (Raspberry Pi 4 and other
# ARM boards); that build is compiled and linked, but only the x86_64 one is run (in QEMU).
#
#   source ~/qnx800/qnxsdp-env.sh      # in bash
#   scripts/build.sh                    # output: build/qnx/ (x86_64), build/qnx-aarch64le/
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

build() { # arch output-dir
	cmake -S "$SRC" -B "$2" -DCMAKE_TOOLCHAIN_FILE="$ROOT/scripts/qnx-$1.cmake" \
		-DLIBSERIALPORT_BUILD_EXAMPLES=ON -DBUILD_TESTING=ON > "$2.cmake.log"
	cmake --build "$2" -j"$(nproc)"
	for prog in test/qnx_smoke demo/gps_monitor; do
		qcc -Vgcc_nto"$1" -std=c99 -D_QNX_SOURCE -Wall -Wextra -Werror -O2 -I"$SRC" -I"$2" \
			-o "$2/$(basename $prog)" "$ROOT/$prog.c" "$2/libserialport.a"
	done
}
build x86_64 "$OUT"
build aarch64le "$OUT-aarch64le"
echo "Built for QNX x86_64 in $OUT and aarch64le in $OUT-aarch64le: libserialport.a, list_ports,"
echo "port_info, send_receive, await_events, test_timing, test_feature_guards, qnx_smoke, gps_monitor"
