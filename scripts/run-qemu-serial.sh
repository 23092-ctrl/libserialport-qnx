#!/usr/bin/env bash
# Boots the QNX 8.0 image made by mkqnximage with a second serial port. The guest sees it as a
# 16550 UART, /dev/ser2 (devc-ser8250); on the host it is a TCP socket on 127.0.0.1:4555, so a
# host program can play the device at the other end of the line. /dev/ser1 stays the console.
#
#   scripts/run-qemu-serial.sh [vm-dir]     (default ~/qnx-vm; ssh -p 2222 root@localhost)
set -euo pipefail
VM=${1:-$HOME/qnx-vm}
cd "$VM"
kvm=(-cpu max)
[ -w /dev/kvm ] && kvm=(-enable-kvm -cpu host)
qemu-system-x86_64 "${kvm[@]}" -smp 2 -m 1G \
	-kernel output/ifs.bin -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 \
	-netdev user,id=net0,hostfwd=tcp::2222-:22 -device virtio-net-pci,netdev=net0 \
	-display none -serial file:"$VM/console.log" \
	-serial tcp:127.0.0.1:4555,server=on,wait=off \
	-pidfile "$VM/qemu.pid" -daemonize
echo "QNX VM started (pid $(cat "$VM/qemu.pid")); /dev/ser2 <-> tcp 127.0.0.1:4555"
