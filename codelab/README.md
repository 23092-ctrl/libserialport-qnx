# Codelab: talk to a serial device on QNX 8.0 with libserialport

GPS receivers, motor controllers, sensors and PLCs talk over serial lines. In this codelab you
build libserialport for QNX 8.0, boot QNX in QEMU with a serial port wired to your host, and
write four small C programs: list the ports, exchange bytes, read a GPS receiver, and detect
when the receiver goes silent.

- **Time:** about 45 minutes (plus the SDP download if you don't have it yet).
- **Level:** you can write C; no QNX experience needed.
- **You will learn:**
  - how QNX exposes serial ports (paths served by driver processes);
  - how to cross-compile for QNX with `qcc` and run the result in a QNX 8.0 VM;
  - the libserialport API: enumerate, open, configure, read and write with timeouts;
  - how to wait for data without polling (`sp_wait()`), and use it as a watchdog.

All the code is in this folder; every output shown below is real, from QNX 8.0 in QEMU.

## What you need

- A Linux host (Ubuntu 22.04/24.04 are QNX's supported hosts; this was written on Arch Linux)
  with `qemu-system-x86_64`, `python3`, `git`, `cmake` and an SSH key (`~/.ssh/id_ed25519.pub`).
- **QNX SDP 8.0**, free for non-commercial use with a
  [QNX Everywhere](https://www.qnx.com/products/everywhere/) license, installed in `~/qnx800`.
- This repository: `git clone https://github.com/23092-ctrl/libserialport-qnx && cd libserialport-qnx`

Run every command below in **bash** (the SDP environment script does not work in zsh), from
the repository root.

## Step 0: build libserialport for QNX

```bash
source ~/qnx800/qnxsdp-env.sh
scripts/build.sh
```

`build.sh` fetches upstream libserialport, applies `patches/0001-qnx-8.0-support.patch` and
cross-compiles with `qcc` through a CMake toolchain file (`scripts/qnx-x86_64.cmake`). You get
`build/qnx/libserialport.a`. Unmodified libserialport does not build on QNX; the patch is what
this repository contributes. In short:

- QNX 8.0's headers refuse a `_POSIX_C_SOURCE` newer than `200809L` with `_XOPEN_SOURCE 700`,
  and need `_QNX_SOURCE` for `timeradd()` and friends;
- RTS/CTS flow control is spelled `IHFLOW | OHFLOW` on QNX;
- a new `qnx.c` backend finds the ports (more on that in step 2).

Then build the codelab programs:

```bash
codelab/build.sh          # build/codelab/step1_ports, step2_loopback, step3_nmea, step4_watchdog
```

Each one is compiled like this, which is all it takes to use the library in your own program:

```bash
qcc -Vgcc_ntox86_64 -std=c99 -D_QNX_SOURCE -Wall -O2 -Ibuild/libserialport \
    -o myprog myprog.c build/qnx/libserialport.a
```

`-Vgcc_ntox86_64` selects the target: for a Raspberry Pi 4 or another ARM board, use
`-Vgcc_ntoaarch64le` and the library in `build/qnx-aarch64le/`.

## Step 1: a QNX VM with a serial cable to your host

Create a QNX 8.0 image once, with `mkqnximage` (it ships with the SDP):

```bash
mkdir -p ~/qnx-vm && (cd ~/qnx-vm && mkqnximage --type=qemu --arch=x86_64 --hostname=boat \
    --ip=dhcp --ssh-ident=$HOME/.ssh/id_ed25519.pub)
```

Boot it with a second serial port:

```bash
scripts/run-qemu-serial.sh        # ssh -p 2222 root@localhost once it has booted
```

The interesting line in that script is:

```
-serial file:console.log  -serial tcp:127.0.0.1:4555,server=on,wait=off
```

QEMU gives the guest two 16550 UARTs. The first is QNX's console. The second appears in QNX
as **`/dev/ser2`**, and its other end is a TCP socket on your host: whatever a host program
writes to `127.0.0.1:4555` arrives on the QNX serial port, and the other way round. That host
program plays the device: `scripts/echo.py` is a loopback wire, `scripts/gps_sim.py` a GPS.

To copy and run a program on QNX:

```bash
scp -P 2222 build/codelab/* root@localhost:/tmp/
ssh -p 2222 root@localhost /tmp/step1_ports
```

## Step 2: list the ports

Open [`step1_ports.c`](step1_ports.c). The heart of it:

```c
struct sp_port **ports;
sp_list_ports(&ports);
for (int i = 0; ports[i]; i++)
	printf("%-12s %-24s %s\n", sp_get_port_name(ports[i]),
	       sp_get_port_description(ports[i]), ...);
sp_free_port_list(ports);
```

Run it on QNX:

```
$ ssh -p 2222 root@localhost /tmp/step1_ports
/dev/ser2    ser2 (devc-ser8250)      native UART
/dev/ser1    ser1 (devc-ser8250)      native UART
```

**How this works on QNX.** There is no `/sys` to read as on Linux. On QNX every device is a
*path* registered by a *resource manager*, an ordinary process: the 16550 driver
`devc-ser8250` registers `/dev/ser1` and `/dev/ser2`, a USB adapter driver registers
`/dev/serusb1`. The backend (`qnx.c` in the patch) lists `/dev/serN` and `/dev/serusbN`, opens
each one, and asks the kernel which process serves it:

```c
struct _server_info info;
ConnectServerInfo(0, fd, &info);                 /* info.pid: the driver process */
snprintf(path, sizeof(path), "/proc/%d/exefile", info.pid);   /* its program name */
```

That is where `(devc-ser8250)` comes from: the description names the actual driver.

## Step 3: send bytes and read them back

Open [`step2_loopback.c`](step2_loopback.c). It opens a port and configures the line:

```c
sp_get_port_by_name("/dev/ser2", &port);
sp_open(port, SP_MODE_READ_WRITE);
sp_set_baudrate(port, 115200);
sp_set_bits(port, 8);
sp_set_parity(port, SP_PARITY_NONE);
sp_set_stopbits(port, 1);                         /* "115200 8N1" */
sp_set_flowcontrol(port, SP_FLOWCONTROL_NONE);
sp_flush(port, SP_BUF_BOTH);                      /* forget anything left on the line */
```

then writes a message and reads the echo, each with a timeout in milliseconds:

```c
sp_blocking_write(port, msg, strlen(msg), 1000);
sp_blocking_read(port, back, strlen(msg), 1000);   /* returns the bytes read, maybe fewer */
```

Start the loopback on the host, then run it:

```
$ python3 scripts/echo.py &
$ ssh -p 2222 root@localhost /tmp/step2_loopback
sent 14 bytes, received 14: "hello from QNX"
```

Try it without `echo.py`: `sp_blocking_read()` returns 0 bytes after one second instead of
hanging, and the program exits with status 1. Always give serial reads a timeout: a device can
be unplugged at any moment.

> On QNX, `speed_t` *is* the baud rate (`B9600 == 9600`), so libserialport can set any rate,
> 250000 or 31250 (MIDI) included, with plain `cfsetospeed()`.

Stop the echo (`kill %1`) before the next step: only one host program can hold port 4555.

## Step 4: read a GPS receiver

A GPS receiver sends lines of text in the NMEA 0183 format, a few per second:

```
$GPRMC,235727.26,A,1805.1480,N,01601.8229,W,4.7,270.0,131226,,,A*4B
```

Fields are separated by commas; field 2 is the fix status (`A` valid, `V` not valid), field 7
the speed in knots. The two hex digits after `*` are a checksum: the XOR of every byte between
`$` and `*`. A receiver may be started in the middle of a sentence, and a noisy line flips
bits, so a reader must resynchronise on `$` and check every checksum.

[`step3_nmea.c`](step3_nmea.c) does exactly that. It reads one byte at a time with a 500 ms
timeout, collects a line, and hands it to `on_sentence()`:

```c
int n = sp_blocking_read(port, &c, 1, 500);
if (c == '$') len = 0;                            /* a sentence starts: resynchronise */
if (c == '\r' || c == '\n') { line[len] = '\0'; on_sentence(line, t); len = 0; }
else line[len++] = c;
```

`scripts/gps_sim.py` plays a boat leaving Nouakchott at 4.7 knots, and misbehaves on purpose:
two corrupted sentences at 8 s, the fix lost from 11 to 14 s, and **silence** from 16 to 18 s,
as if the cable were unplugged. Run both for 20 seconds:

```
$ python3 scripts/gps_sim.py --duration 22 &
$ ssh -p 2222 root@localhost /tmp/step3_nmea /dev/ser2 20
[  0.5 s] RMC  fix valid  speed 4.7 kn
  ...
[  7.5 s] bad checksum: $GPRMC,235727.26,A,1<05.1480,N,01601.8229,W,4.7,270.0,131226,,,A*4B
[  8.5 s] bad checksum: $GPRMC,235728.26,A,1<05.1480,N,01601.8242,W,4.7,270.0,131226,,,A*49
[  9.5 s] RMC  fix valid  speed 4.7 kn
[ 10.5 s] RMC  fix LOST   speed 4.7 kn
  ...
[ 13.5 s] RMC  fix valid  speed 4.7 kn
[ 14.5 s] RMC  fix valid  speed 4.7 kn
[ 17.5 s] RMC  fix valid  speed 4.7 kn
  ...
```

The flipped bit (`1805` became `1<05`) is caught by the checksum, and the lost fix is reported.
But look between 14.5 s and 17.5 s: **the receiver went silent for three seconds and the
program said nothing.** For a boat's navigation, that is the worst fault to miss.

## Step 5 (exercise): a watchdog for a silent receiver

Make the reader report `GPS SILENT` when no data has arrived for one second, and `GPS back`
when data returns.

Copy `step3_nmea.c` to `step4.c` and change the read loop. You could keep the one-byte reads
and count empty timeouts, but libserialport has a better tool: **`sp_wait()`** sleeps until one
of a set of events happens on one or more ports, or until a timeout passes. Under the hood it
is `poll()`, so the program uses no CPU while it waits.

Hints:

1. Build an event set once, before the loop:
   ```c
   struct sp_event_set *events;
   sp_new_event_set(&events);
   sp_add_port_events(events, port, SP_EVENT_RX_READY);
   ```
2. In the loop, `sp_wait(events, 1000)` returns after at most one second. Then
   `sp_nonblocking_read(port, buf, sizeof(buf))` returns whatever has arrived: if that is 0
   bytes, the second passed in silence.
3. Report the silence once, not every second: keep a `silent` flag.
4. Free the set at the end: `sp_free_event_set(events)`.

Build it like the others (`codelab/build.sh` builds every `codelab/step*.c`), copy it to QNX
and run it against the simulator. Expected output:

```
[ 13.5 s] RMC  fix valid  speed 4.7 kn
[ 14.5 s] RMC  fix valid  speed 4.7 kn
[ 15.5 s] GPS SILENT: no data for 1000 ms
[ 17.5 s] GPS back
[ 17.5 s] RMC  fix valid  speed 4.7 kn
```

The last sentence arrived at 14.5 s, so the alarm comes exactly one second later.

**Solution:** [`solutions/step4_watchdog.c`](solutions/step4_watchdog.c).

## Going further

- **Ask the receiver for more.** Many receivers accept commands on the same line. Send
  `$PMTK220,200*2C\r\n` with `sp_blocking_write()`: the simulator (like a MediaTek GPS) answers
  `$PMTK001,220,3*..` and switches to 5 fixes per second. `demo/gps_monitor.c` does this, and
  decodes position, course and satellites from `$GPGGA` too; run it with `scripts/gps-demo.sh`.
- **Several devices at once.** Add more ports to the same event set: one `sp_wait()` watches
  a GPS, a sonar and a motor controller together.
- **Real hardware.** On a Raspberry Pi 4 with QNX 8.0, build with `-Vgcc_ntoaarch64le` against
  `build/qnx-aarch64le/libserialport.a`; a USB serial adapter appears as `/dev/serusb1`.
- **Under the hood.** `test/qnx_smoke.c` exercises the rest of the API on QNX: baud rates up
  to 921600, RTS/CTS flow control, queues, line signals and break.

## Troubleshooting

| Symptom | Cause |
|---|---|
| `source: ... qnxsdp-env.sh` errors | Run it in bash, not zsh |
| `ssh: connect to host localhost port 2222: Connection refused` | The VM is still booting; wait a few seconds |
| `ConnectionRefusedError` from `echo.py` / `gps_sim.py` | The VM is not running (QEMU opens port 4555) |
| A host script starts but receives nothing | Another host script is still connected to port 4555 (QEMU serves one client); stop it |
| `step2_loopback` receives 0 bytes | `echo.py` is not running |
| Bytes from a previous program are read first | Call `sp_flush(port, SP_BUF_INPUT)` after opening |

Stop the VM with `kill $(cat ~/qnx-vm/qemu.pid)`.
