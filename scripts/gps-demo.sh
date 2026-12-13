#!/usr/bin/env bash
# The GPS demo: scripts/gps_sim.py plays a marine GPS on the far end of /dev/ser2, and
# gps_monitor reads it on QNX through libserialport.
#
#   scripts/gps-demo.sh      (after build.sh and run-qemu-serial.sh)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SSH=(ssh -o LogLevel=ERROR -p 2222 root@localhost)
scp -q -o LogLevel=ERROR -P 2222 "$ROOT/build/qnx/gps_monitor" root@localhost:/tmp/
python3 "$ROOT/scripts/gps_sim.py" --duration 24 > "$ROOT/build/gps_sim.log" 2>&1 &
SIM=$!
trap 'kill $SIM 2>/dev/null || true' EXIT
"${SSH[@]}" 'echo "# ./gps_monitor -t 22"; /tmp/gps_monitor -t 22'
wait $SIM || true
echo "--- host side (gps_sim.py):"; cat "$ROOT/build/gps_sim.log"
