#!/usr/bin/env bash
# Builds the codelab programs for QNX 8.0 x86_64 against the library made by scripts/build.sh.
#
#   source ~/qnx800/qnxsdp-env.sh && codelab/build.sh     (output: build/codelab/)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
LIB=$ROOT/build/qnx
OUT=$ROOT/build/codelab
: "${QNX_TARGET:?source ~/qnx800/qnxsdp-env.sh first (in bash)}"
[ -f "$LIB/libserialport.a" ] || { echo "run scripts/build.sh first"; exit 1; }
mkdir -p "$OUT"
for src in "$ROOT"/codelab/step*.c "$ROOT"/codelab/solutions/*.c; do
	prog=$(basename "$src" .c)
	qcc -Vgcc_ntox86_64 -std=c99 -D_QNX_SOURCE -Wall -Wextra -Werror -O2 \
		-I"$ROOT/build/libserialport" -o "$OUT/$prog" "$src" "$LIB/libserialport.a"
	echo "built $OUT/$prog"
done
