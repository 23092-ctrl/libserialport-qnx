# libserialport on QNX 8.0

A port of [libserialport](https://github.com/hpax/libserialport), the cross-platform C library
for serial ports, to **QNX 8.0**. Serial ports are how robots, boats and machines talk to GPS
receivers, motor controllers, sensors and PLCs; with this port, programs written against
libserialport on Linux, macOS, FreeBSD or Windows build and run on QNX unchanged.

- **Upstream:** https://github.com/hpax/libserialport (actively maintained fork of
  [sigrok's libserialport](https://sigrok.org/wiki/Libserialport), whose GitHub mirror does not
  take pull requests). Tested at upstream commit `54b4e74`.
- **This repository:** the patch, the QNX build files and scripts, a test program, and the
  results. It does not copy upstream's history: `scripts/build.sh` fetches upstream and applies
  the patch.
- **Demo video (2:21):** https://youtu.be/OydYt9qYqCw
- **Codelab:** [codelab/](codelab/README.md): talk to a serial device on QNX 8.0 with
  libserialport, in four small C programs and one exercise (about 45 minutes).
- **Pull request upstream:** not opened yet; the patch is written against upstream's current
  `master` and is ready to propose.

## Before: upstream does not build on QNX

Cross-compiling unmodified libserialport for QNX 8.0 stops with:

```
sys/platform.h:169: error: #error This POSIX_C_SOURCE is unsuported with XOPEN_SOURCE
serialport_posix.c:146: error: 'IMAXBEL' undeclared
serialport_posix.c:410: error: 'CRTSCTS' undeclared
timing.c:85: error: expected expression before '>' token        (timeradd/timercmp hidden)
```

and, less visibly, CMake's feature checks fail on QNX for the same reason, so `flock()`,
`realpath()`, `clock_gettime()` and `tcdrain()` are all reported missing. Even once built, the
library could not enumerate ports on QNX (`NO_ENUMERATION`) or describe them.

## What the port changes

`patches/0001-qnx-8.0-support.patch` (6 files) touches build configuration, adds one backend
and fixes one call for QNX:

| Change | Why |
|---|---|
| Cap `_POSIX_C_SOURCE` at `200809L` on QNX (header and CMake checks) | QNX 8.0 headers refuse anything newer together with `_XOPEN_SOURCE 700` |
| Define `_QNX_SOURCE` with the other platform extension macros | Exposes `timeradd()`, `IMAXBEL`, ... on QNX, like `_NETBSD_SOURCE` on NetBSD |
| `CRTSCTS` = `IHFLOW \| OHFLOW` on QNX | QNX has no `CRTSCTS`; RTS/CTS hardware flow control is two `c_cflag` bits |
| New backend `qnx.c`: `list_ports()`, `get_port_details()` | Port enumeration and descriptions on QNX |
| `qnx.c` added to CMake and autotools for `nto-qnx*` | Both build systems |
| `sp_start_break()`/`sp_end_break()` use `devctl(DCMD_CHR_SERCTL)` on QNX | QNX serial drivers reject `TIOCSBRK` (`ENOTTY`); found by the extended smoke test |

Three QNX-specific points:

- **Enumeration.** QNX serial drivers register their devices as paths in the path space:
  `/dev/serN` for UARTs (devc-ser8250, devc-serpl011, ...) and `/dev/serusbN` for USB adapters
  (devc-serusb). The backend lists those that open as a tty, and also those that exist but
  are busy or not accessible to the caller (`EBUSY`, `EACCES`), so a port in use still shows up.
- **Descriptions name the driver.** On QNX every path belongs to a resource-manager process.
  The backend asks the kernel which process serves the open port (`ConnectServerInfo()`) and
  reads its program name from `/proc/<pid>/exefile`, so a port is described as
  `ser2 (devc-ser8250)`.
- **Any baud rate.** QNX's `speed_t` is the baud rate itself (`B9600 == 9600`), so the existing
  `SPEED_T_IS_SANE` path passes any rate straight to `cfsetospeed()`: no special ioctl as on
  Linux (`BOTHER`) or macOS (`IOSSIOSPEED`).

## Results on QNX 8.0

QNX 8.0 x86_64 in QEMU (KVM). The VM gets a second 16550 UART, `/dev/ser2` (devc-ser8250),
whose far end is a TCP socket on the host; `scripts/echo.py` there echoes every byte, like a
wire between TX and RX. Output of `scripts/test-on-qnx.sh` (from a clean clone; upstream's
progress lines trimmed, full log in `build/test-on-qnx.log` when you run it):

```
QNX boat 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64
# ./test_timing
timing: passed
# ./test_feature_guards
feature_guards: passed
# ./list_ports
Found port: /dev/ser2
Found port: /dev/ser1
Found 2 ports.
# ./port_info /dev/ser2
Port name: /dev/ser2
Description: ser2 (devc-ser8250)
Type: Native
# ./send_receive /dev/ser2
Setting port to 9600 8N1, no flow control.
Sent 6 bytes successfully.
Received 6 bytes successfully.
Received 'Hello!'.
# ./qnx_smoke /dev/ser2
== enumeration
  /dev/ser2    ser2 (devc-ser8250)
  /dev/ser1    ser1 (devc-ser8250)
== baud rates on /dev/ser2
  set    9600 -> ok, read back 9600
  set  115200 -> ok, read back 115200
  set  230400 -> ok, read back 230400
  set  250000 -> ok, read back 250000
  set  460800 -> ok, read back 460800
  set  921600 -> ok, read back 921600
  set   31250 -> ok, read back 31250
== RTS/CTS flow control
  enabled:  rts=flow-control cts=flow-control
  disabled: cts=ignore
== 4096 bytes through the port at 115200 8N1
  sent 4096, received 4096, mismatched 0, 369 ms
== queues, events, signals, break
  output queue: 0 before drain, 0 after
  sp_wait returned after 0 ms; 64 bytes waiting, 64 read, identical
  sp_wait on a silent line timed out after 300 ms (300 asked)
  signals: CTS 1 DSR 1 DCD 1 RI 0
  break started and ended
== PASSED (0 failures)
```

`test_timing` and `test_feature_guards` are upstream's unit tests, cross-built with
`BUILD_TESTING=ON` and run on QNX. `list_ports`, `port_info` and `send_receive` are upstream's
own examples, unchanged. `test/qnx_smoke.c` adds the rest: baud rates, flow control, a 4 KiB
transfer, and the queue, wait and line calls (`sp_output_waiting()`, `sp_drain()`, `sp_wait()`
with data and on a silent line, `sp_input_waiting()`, `sp_get_signals()`, `sp_start_break()` /
`sp_end_break()`). 4096 bytes in 330 to 370 ms (runs vary) is 11 to 12 KB/s, matching 115200
baud 8N1 (11.5 KB/s): QEMU paces its emulated UART.

**ARM.** `scripts/build.sh` also cross-builds the library, the tests and the demo for
**aarch64le** (Raspberry Pi 4 and other ARM boards running QNX 8.0), without warnings. Those
binaries are built and linked, not run: there is no ARM board or ARM VM in this setup.

### Demo: a marine GPS on QNX

`demo/gps_monitor.c` is what a boat's navigation process would run: it finds the serial port
with `sp_list_ports()`, opens it at 9600 8N1, asks the receiver for 5 fixes per second with the
standard `$PMTK220,200` command, then reads NMEA 0183 sentences, checks every checksum, decodes
`$GPRMC` and `$GPGGA`, and reports what navigation must not miss. On the host,
`scripts/gps_sim.py` plays the GPS: a boat leaving the beach at Nouakchott at 2.4 m/s, heading
west, with two corrupted sentences at 8 s, a lost fix from 11 to 14 s, and a silent receiver
from 16 to 18 s. Output of `scripts/gps-demo.sh` on QNX:

```
# ./gps_monitor -t 22
found /dev/ser2: ser2 (devc-ser8250)
found /dev/ser1: ser1 (devc-ser8250)
GPS on /dev/ser2, 9600 8N1
-> $PMTK220,200*2C
[  0.0 s] receiver acknowledged command 220 (status 3)
[  1.0 s] FIX acquired
[  1.1 s] 18.08580 -16.03022   4.7 kn  course 270  sats 9  quality 1
  ...
[  8.0 s] bad checksum, sentence dropped (1 so far)
[  8.2 s] bad checksum, sentence dropped (2 so far)
  ...
[ 11.0 s] FIX LOST: position not valid
[ 14.0 s] FIX acquired
  ...
[ 16.8 s] GPS SILENT: no valid sentence for 1000 ms
[ 18.0 s] GPS back
  ...
22 s: 191 valid sentences (94 RMC, 4.3/s), 2 with a bad checksum
```

Every fault the simulator injected was reported, and nothing else. The reader starts by
skipping to the next `$`, since it may open the port in the middle of a sentence.

The patch also leaves the other platforms as they were: on Linux, the CMake build and
upstream's tests (`ctest`: 2 of 2) pass with the patch applied, and the autotools build for QNX
(`./configure --host=x86_64-pc-nto-qnx8.0.0`) builds the shared library without warnings.

## Build and run

Tested with **QNX SDP 8.0** (non-commercial QNX Everywhere license), target **x86_64 in QEMU**
with KVM, toolchain **qcc / GCC 12.2.0 (`gcc_ntox86_64`)**, CMake 3.x, on an Arch Linux host
(Ubuntu 22.04/24.04 are QNX's supported hosts).

```bash
# 1. Build: fetch upstream, apply the patch, cross-compile (build/qnx/, build/qnx-aarch64le/)
bash
source ~/qnx800/qnxsdp-env.sh
scripts/build.sh

# 2. A QNX 8.0 VM with a second serial port (once: mkqnximage, which ships with the SDP)
mkdir -p ~/qnx-vm && (cd ~/qnx-vm && mkqnximage --type=qemu --arch=x86_64 --hostname=boat \
    --ip=dhcp --ssh-ident=$HOME/.ssh/id_ed25519.pub)
scripts/run-qemu-serial.sh            # /dev/ser2 in the guest <-> tcp 127.0.0.1:4555 on the host

# 3. Run upstream's unit tests and examples, and the smoke test, on QNX
scripts/test-on-qnx.sh

# 4. The GPS demo
scripts/gps-demo.sh
```

To use the library in your own QNX program, link `build/qnx/libserialport.a` and include
`libserialport.h`, exactly as on other systems.

## Limits

- Tested in QEMU with an emulated 16550 UART, not on real hardware.
- Baud rates are reported as accepted by devc-ser8250 and read back; whether a physical UART
  can produce a given rate depends on its clock.
- aarch64le is cross-built only, not run.
- `/dev/serusbN` (USB adapters) is handled by name and reported as USB, but was not tested
  (no USB serial adapter in the VM); USB vendor and product ids are not reported.
- In this VM `sp_output_waiting()` reports 0 even right after a 64-byte write, so the call
  succeeds but a non-empty output queue was never observed and its count is not verified.
  Likewise the break is accepted by devc-ser8250, but QEMU does not carry it over the TCP
  line, so it is not observed at the far end.
- On QNX 8.0, `TIOCEXCL` is accepted but does not stop a second process from opening the port
  (tested as root), so exclusive access is advisory there.
- Upstream's `send_receive` example does not empty the input buffer first, so bytes left on the
  line by an earlier program (for example the GPS demo) are read instead of its own; the smoke
  test and the GPS monitor call `sp_flush()` before reading.
- Without flow control, devc-ser8250 drops input beyond its buffer (2048 bytes by default, its
  `-I` option), as a real line would; the smoke test reads as it sends.

## Layout

| Path | Contents |
|---|---|
| `patches/0001-qnx-8.0-support.patch` | The port, against upstream commit `54b4e74` |
| `scripts/build.sh` | Fetch upstream, apply the patch, cross-build for QNX (x86_64, aarch64le) |
| `scripts/qnx-x86_64.cmake`, `scripts/qnx-aarch64le.cmake` | CMake toolchain files for QNX 8.0 x86_64 and aarch64le |
| `scripts/run-qemu-serial.sh` | Boot the QNX VM with a second serial port on TCP |
| `scripts/echo.py` | Host end of that serial line: echoes every byte |
| `scripts/test-on-qnx.sh` | Copy the build to QNX and run upstream's tests, examples and the smoke test |
| `test/qnx_smoke.c` | Enumeration, baud rates, flow control, a 4 KiB transfer, queues, `sp_wait()`, signals, break |
| `demo/gps_monitor.c` | Reads a marine GPS (NMEA 0183) through libserialport on QNX |
| `scripts/gps_sim.py`, `scripts/gps-demo.sh` | The GPS on the host side, and the demo runner |
| `codelab/` | Codelab: four step programs, an exercise and its solution, `codelab/build.sh` |

## License

LGPL-3.0-or-later, like libserialport (`LICENSE`). Built for the QNX Global Hackathon 2026,
category Open-Source Contribution & Ports, with Claude Code (Anthropic's Claude), directed,
reviewed and tested by the author.
