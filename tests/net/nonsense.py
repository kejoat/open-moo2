# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""A stranger at the line of network play (#2457, #2483): sends packets that are none to a port of this computer.

    py -3 -I nonsense.py PORT                until it is ended
    py -3 -I nonsense.py --test PROGRAM      while the test program runs its hidden test [.stranger]; its exit code

The second way opens ports: ctest does it on Linux only (network_stranger), never on somebody's Windows computer.

Some are random, some begin like a packet of the network library's handshake, some hold fields that can be read but make
no sense. Only 127.0.0.1.
"""
import os
import random
import signal
import socket
import subprocess
import sys
import time


def number(value: int) -> bytes:
    """A number with seven bits in a byte."""
    out = bytearray()
    while value >= 128:
        out.append(value % 128 + 128)
        value //= 128
    return bytes(out + bytes([value]))


def fields(luck: random.Random, depth: int = 0) -> bytes:
    """Fields as protobuf writes them, with made-up numbers and lengths; some hold others."""
    out = b""
    for _ in range(luck.randrange(1, 8)):
        kind = luck.choice([0, 1, 2, 2, 5])
        out += number(luck.randrange(1, 20) * 8 + kind)
        if kind == 0:
            out += number(luck.choice([0, 1, 10, 2**31, 2**32 - 1, 2**64 - 1]))
        elif kind == 2:
            held = fields(luck, depth + 1) if depth < 3 and luck.random() < 0.6 else luck.randbytes(luck.choice([0, 8, 32, 64]))
            out += number(len(held)) + held
        else:
            out += luck.randbytes(8 if kind == 1 else 4)
    return out


def free_port() -> int:
    """A port nobody uses at the moment."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as line:
        line.bind(("127.0.0.1", 0))
        return line.getsockname()[1]


def main() -> int:
    test = None
    if sys.argv[1] == "--test":
        port = free_port()
        os.environ["OPENMOO2_LINE_TESTS"] = "1"  # the test program gets both
        os.environ["OPENMOO2_STRANGER_PORT"] = str(port)
        test = subprocess.Popen([sys.argv[2], "[.stranger]"])
    else:
        port = int(sys.argv[1])
    luck = random.Random(2457)
    sent = 0
    line = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    def stop(*_: object) -> None:
        print(f"nonsense: {sent} packets sent", flush=True)
        sys.exit(0)

    signal.signal(signal.SIGTERM, stop)
    while True:
        size = luck.choice([0, 1, 4, 5, 33, 200, 512, 1200, 1300])
        data = bytearray(luck.randbytes(size))
        # The kinds of the handshake are 32 to 39 in the first byte; the length of its fields comes next.
        if size > 4 and luck.random() < 0.5:
            data[0] = luck.randrange(32, 40)
            data[1:3] = luck.choice([0, 3, size - 3, 65535]).to_bytes(2, "little")
        elif luck.random() < 0.5:
            held = fields(luck)[:1200]
            kind = luck.randrange(32, 38)
            # 34 and 35 hold the fields at once, the others behind their length and filled up to 512 bytes.
            data = bytearray([kind]) + (b"" if kind in (34, 35) else len(held).to_bytes(2, "little")) + held
            data += bytes(0 if kind in (34, 35) else max(0, 512 - len(data)))
        try:
            line.sendto(data, ("127.0.0.1", port))
        except OSError:
            pass  # nobody listens yet
        sent += 1
        if sent % 20 == 0:
            if test and test.poll() is not None:
                print(f"nonsense: {sent} packets sent", flush=True)
                return test.returncode
            time.sleep(0.002)


if __name__ == "__main__":
    sys.exit(main())
