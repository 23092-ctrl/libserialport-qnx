# Host side of the second QEMU serial port: echoes every byte back, like a loopback wire
# between TX and RX.
import socket

s = socket.create_connection(("127.0.0.1", 4555))
n = 0
while True:
    d = s.recv(4096)
    if not d:
        break
    n += len(d)
    s.sendall(d)
    print(f"echoed {len(d)} bytes (total {n})", flush=True)
