#!/usr/bin/env bash
# Copies the QNX build to the VM, connects an echo program to the far end of /dev/ser2, and runs
# upstream's unit tests, the library's examples and the smoke test on QNX.
#
#   scripts/test-on-qnx.sh      (after build.sh and run-qemu-serial.sh)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/build/qnx
SSH=(ssh -o LogLevel=ERROR -p 2222 root@localhost)

for i in $(seq 1 30); do "${SSH[@]}" -o BatchMode=yes -o ConnectTimeout=2 true 2>/dev/null && break; sleep 2; done
scp -q -o LogLevel=ERROR -P 2222 "$OUT"/{test_timing,test_feature_guards,list_ports,port_info,send_receive,qnx_smoke} root@localhost:/tmp/

python3 "$ROOT/scripts/echo.py" > "$ROOT/build/echo.log" 2>&1 &
ECHO=$!
trap 'kill $ECHO 2>/dev/null || true' EXIT
sleep 1

"${SSH[@]}" 'cd /tmp && uname -a &&
	echo "# ./test_timing" && ./test_timing && echo "timing: passed" &&
	echo "# ./test_feature_guards" && ./test_feature_guards && echo "feature_guards: passed" &&
	echo "# ./list_ports" && ./list_ports &&
	echo "# ./port_info /dev/ser2" && ./port_info /dev/ser2 &&
	echo "# ./send_receive /dev/ser2" && ./send_receive /dev/ser2 &&
	echo "# ./qnx_smoke /dev/ser2" && ./qnx_smoke /dev/ser2'
