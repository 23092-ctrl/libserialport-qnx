"""A marine GPS receiver on the far end of the QNX VM's second serial port (tcp 127.0.0.1:4555).

Sends NMEA 0183 sentences ($GPRMC, $GPGGA) for a boat leaving the beach at Nouakchott at
2.4 m/s, heading west, and answers the MediaTek-style rate command $PMTK220 the way such
receivers do: 1 Hz until asked, then the requested rate. Then it misbehaves like real hardware:

    t =  8 s   two sentences with a flipped bit (bad checksum)
    t = 11 s   fix lost for 3 s (RMC status V, GGA quality 0), sentences keep coming
    t = 16 s   silence for 2 s, as if the cable were unplugged
    t = 18 s   back to normal

    python3 scripts/gps_sim.py [--duration 24]
"""
import argparse
import math
import socket
import time

LAT0, LON0 = 18.0858, -16.0302  # off the beach at Nouakchott
SPEED_MS, COURSE = 2.4, 270.0   # west


def checksum(body: str) -> str:
    c = 0
    for ch in body:
        c ^= ord(ch)
    return f"{c:02X}"


def sentence(body: str) -> bytes:
    return f"${body}*{checksum(body)}\r\n".encode()


def dm(value: float, lat: bool) -> str:
    """Degrees to NMEA ddmm.mmmm / dddmm.mmmm with hemisphere."""
    hemi = ("N" if value >= 0 else "S") if lat else ("E" if value >= 0 else "W")
    v = abs(value)
    d = int(v)
    m = (v - d) * 60
    return (f"{d:02d}{m:07.4f}" if lat else f"{d:03d}{m:07.4f}") + "," + hemi


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--duration", type=float, default=24.0)
    args = ap.parse_args()

    s = socket.create_connection(("127.0.0.1", 4555))
    s.setblocking(False)
    rate_hz, rx = 1.0, b""
    start = time.monotonic()
    next_fix = start
    bad_left = 0
    print("gps_sim: sending NMEA at 1 Hz", flush=True)

    while (t := time.monotonic() - start) < args.duration:
        # Commands from the QNX side, e.g. $PMTK220,200*2C (update every 200 ms).
        try:
            rx += s.recv(4096)
        except BlockingIOError:
            pass
        while b"\n" in rx:
            line, rx = rx.split(b"\n", 1)
            line = line.strip().decode(errors="replace")
            if line.startswith("$PMTK220,"):
                body = line[1:line.index("*")]
                ok = line[line.index("*") + 1:] == checksum(body)
                if ok:
                    rate_hz = 1000.0 / int(body.split(",")[1])
                    s.sendall(sentence("PMTK001,220,3"))  # 3 = command succeeded
                    print(f"gps_sim: got {line}, now {rate_hz:g} Hz", flush=True)

        if time.monotonic() < next_fix:
            time.sleep(0.005)
            continue
        next_fix += 1.0 / rate_hz
        if 16.0 <= t < 18.0:
            continue  # unplugged: nothing at all

        dist = SPEED_MS * t
        lat = LAT0
        lon = LON0 - dist / (111_320 * math.cos(math.radians(LAT0)))
        fix = not (11.0 <= t < 14.0)
        utc = time.gmtime()
        hms = time.strftime("%H%M%S", utc) + f".{int((time.time() % 1) * 100):02d}"
        date = time.strftime("%d%m%y", utc)
        knots = SPEED_MS * 1.943844
        rmc = sentence(f"GPRMC,{hms},{'A' if fix else 'V'},{dm(lat, True)},{dm(lon, False)},"
                       f"{knots:.1f},{COURSE:.1f},{date},,,{'A' if fix else 'N'}")
        gga = sentence(f"GPGGA,{hms},{dm(lat, True)},{dm(lon, False)},{1 if fix else 0},"
                       f"{9 if fix else 0:02d},0.9,0.5,M,22.0,M,,")
        if t >= 8.0 and bad_left < 2:  # the next two sentences after 8 s
            bad_left += 1
            rmc = bytearray(rmc)
            rmc[20] ^= 0x04  # a flipped bit on the line
            rmc = bytes(rmc)
        s.sendall(rmc + gga)
    print("gps_sim: done", flush=True)


if __name__ == "__main__":
    main()
