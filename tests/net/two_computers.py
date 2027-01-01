# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""A network game between several computers, made out of one (#2595): every end runs in a network of its own.

    py -3 -I two_computers.py TEST_PROGRAM

Linux can give a program its own network: cards, addresses and routes that nobody else has ("network namespace"). Here a
virtual switch joins them, so that the packets go from card to card as between real computers:

    host    192.168.77.2 (with the way out), 10.77.0.2 (a second card), 100.64.77.2 (a private network over the internet)
    anna, ben, carl, dora    192.168.77.3 to .6, the same home
    far, far2                203.0.113.7 and .8, other homes (addresses kept for examples)
    tail                     100.64.77.3, in the private network

Needs the rights of the administrator, and the programs listen at addresses that others could reach. So it does something only
on a machine of GitHub; anywhere else it ends with 77, which ctest shows as skipped.
"""
import getpass
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

PORT = 47624
SWITCH = "omoo-switch"
HOMES = {"host": "192.168.77.2", "anna": "192.168.77.3", "ben": "192.168.77.4", "carl": "192.168.77.5", "dora": "192.168.77.6"}
FAR = {"far": "203.0.113.7", "far2": "203.0.113.8"}


def run(*words: str, check: bool = True) -> str:
    """A command of the administrator; its output."""
    done = subprocess.run(["sudo", "-n", *words], capture_output=True, text=True, check=False)
    if check and done.returncode != 0:
        raise SystemExit(f"two computers: {' '.join(words)} ended with {done.returncode}: {done.stderr.strip()}")
    return done.stdout


def inside(name: str, *words: str, check: bool = True) -> str:
    """The same in the network of one computer."""
    return run("ip", "netns", "exec", f"omoo-{name}", *words, check=check)


def build() -> None:
    """The switch and a cable from it to each computer."""
    run("ip", "netns", "add", SWITCH)
    run("ip", "netns", "exec", SWITCH, "ip", "link", "add", "sw", "type", "bridge")
    run("ip", "netns", "exec", SWITCH, "ip", "link", "set", "sw", "up")
    for n, name in enumerate([*HOMES, *FAR, "tail"]):
        run("ip", "netns", "add", f"omoo-{name}")
        run("ip", "link", "add", f"omoo{n}", "type", "veth", "peer", "name", "card", "netns", f"omoo-{name}")
        run("ip", "link", "set", f"omoo{n}", "netns", SWITCH)
        run("ip", "netns", "exec", SWITCH, "ip", "link", "set", f"omoo{n}", "master", "sw", "up")
        inside(name, "ip", "link", "set", "lo", "up")
        inside(name, "ip", "link", "set", "card", "up")
    for name, address in HOMES.items():
        inside(name, "ip", "addr", "add", f"{address}/24", "dev", "card")
    for name, address in FAR.items():
        inside(name, "ip", "addr", "add", f"{address}/24", "dev", "card")
        inside(name, "ip", "route", "add", "192.168.77.0/24", "dev", "card")
    inside("tail", "ip", "addr", "add", "100.64.77.3/24", "dev", "card")
    # The router passes the port on and leaves the sender's address: for the host the packets come from there.
    inside("host", "ip", "route", "add", "default", "via", "192.168.77.1", "dev", "card")
    inside("host", "ip", "route", "add", "203.0.113.0/24", "dev", "card")
    for card, address in {"second": "10.77.0.2/24", "tunnel": "100.64.77.2/24"}.items():
        inside("host", "ip", "link", "add", "link", "card", "name", card, "type", "macvlan", "mode", "bridge")
        inside("host", "ip", "addr", "add", address, "dev", card)
        inside("host", "ip", "link", "set", card, "up")


def take_down() -> None:
    for name in [*HOMES, *FAR, "tail"]:
        run("ip", "netns", "del", f"omoo-{name}", check=False)
    run("ip", "netns", "del", SWITCH, check=False)


class End:
    """One program in the network of one computer."""

    def __init__(self, root: pathlib.Path, program: str, name: str, part: str, **more: str) -> None:
        self.name = name
        self.orders = 0
        self.folder = pathlib.Path(tempfile.mkdtemp(prefix=f"{name}-", dir=root))
        words = {"OPENMOO2_END": str(self.folder), "OPENMOO2_NETWORK_TESTS": "1", "OPENMOO2_LINE_TESTS": "1", "OPENMOO2_MUTE": "1",
                 "SDL_VIDEO_DRIVER": "offscreen", "SDL_AUDIO_DRIVER": "dummy", **more}
        self.log = open(self.folder / "log.txt", "wb")
        self.process = subprocess.Popen(
            ["sudo", "-n", "ip", "netns", "exec", f"omoo-{name}", "sudo", "-n", "-u", getpass.getuser(), "env",
             *(f"{key}={value}" for key, value in words.items()), program, f"[.two-computers-{part}]"],
            stdin=subprocess.DEVNULL, stdout=self.log, stderr=subprocess.STDOUT)

    def says(self) -> dict[str, str]:
        """What it sees now: the first word of each line, and the rest; seats as "seat 1"."""
        try:
            lines = (self.folder / "says.txt").read_text().splitlines()
        except FileNotFoundError:
            return {}
        out = {}
        for line in lines:
            key, _, rest = line.partition(" ")
            if key == "seat":
                number, _, rest = rest.partition(" ")
                key = f"seat {number}"
            out[key] = rest
        return out

    def until(self, what: str, there, most: float = 30.0) -> dict[str, str]:
        end = time.monotonic() + most
        while True:
            now = self.says()
            if now and there(now):
                print(f"two computers: {self.name}: {what}", flush=True)
                return now
            if self.process.poll() is not None or time.monotonic() > end:
                self.log.flush()
                log = (self.folder / "log.txt").read_text(errors="replace")[-3000:]
                raise SystemExit(f"two computers: {self.name}: not within {most:.0f} s: {what}. It says {now}, log:\n{log}")
            time.sleep(0.05)

    def do(self, order: str) -> dict[str, str]:
        self.orders += 1
        fresh = self.folder / "do.new"
        fresh.write_text(order + "\n")
        fresh.rename(self.folder / f"do-{self.orders}.txt")
        return self.until(f"has done: {order}", lambda now: now["done"] == str(self.orders)) if order != "stop" else {}

    def stop(self) -> None:
        if self.process.poll() is None:
            self.do("stop")
        code = self.process.wait(timeout=60)
        if code != 0:
            raise SystemExit(f"two computers: {self.name} ended with {code}:\n{(self.folder / 'log.txt').read_text(errors='replace')[-3000:]}")


def listens() -> set[str]:
    """Where UDP is open at the host."""
    return {line.split()[3] for line in inside("host", "ss", "-H", "-l", "-u", "-n").splitlines()}


def expect(what: str, holds: bool, more: object = "") -> None:
    if not holds:
        raise SystemExit(f"two computers: wrong: {what} {more}")
    print(f"two computers: {what}", flush=True)


def play(root: pathlib.Path, program: str) -> None:
    host = End(root, program, "host", "host")
    place = f"{HOMES['host']}:{PORT}"
    now = host.until("is open at its address at home", lambda s: s["place"] == place)
    expect("nothing but that one address is open, on no other card and not for IPv6", listens() == {place}, listens())

    def code(seat: int) -> str:
        return host.until(f"seat {seat} has a code", lambda s: s[f"seat {seat}"].split()[1] != "-")[f"seat {seat}"].split()[1]

    def guest(name: str, seat_code: str, at: str = place) -> End:
        return End(root, program, name, "guest", OPENMOO2_CODE=seat_code, OPENMOO2_PLACE=at)

    def comes(name: str, seat: int, at: str = place) -> End:
        it = guest(name, code(seat), at)
        it.until("is in", lambda s: s["here"] == "1")
        host.until(f"sees {name} on seat {seat}", lambda s: s[f"seat {seat}"].startswith("here"))
        return it

    def stays_out(name: str, seat: int, why: str, at: str = place) -> None:
        it = guest(name, code(seat), at)
        said = it.until(f"stays out: {why}", lambda s: s["end"] != "-", 60)
        expect(f"{name} was never in", said["came"] == "0", said)
        it.stop()

    anna = comes("anna", 1)

    # Carl types wrong codes. It is his address alone that is not heard after that, neither Anna's nor Dora's.
    right = code(2)
    wrong = right[:-1] + ("B" if right[-1] == "A" else "A")
    for _ in range(5):
        carl = guest("carl", wrong)
        carl.until("has typed a wrong code", lambda s: s["end"] != "-")
        carl.stop()
    stays_out("carl", 2, "five wrong codes came from there")
    dora = comes("dora", 2)
    expect("Anna is still in", anna.says()["here"] == "1" and anna.says()["cuts"] == "0", anna.says())

    # Another home: only with the switch. Off again, whoever has a seat stays, and the next one does not get in.
    stays_out("far", 3, "the switch is off")
    host.do("others 1")
    far = comes("far", 3)
    now = host.do("others 0")
    expect("the switch is off again", now["others"] == "0", now)
    host.do("anew 2")
    dora.until("has lost the seat", lambda s: s["end"] != "-" or s["here"] == "0")
    dora.stop()
    stays_out("far2", 2, "the switch is off again")
    expect("who came from another home before is still in", far.says()["here"] == "1" and far.says()["cuts"] == "0", far.says())

    # A bad line: late, lost and mixed up. Not every kernel has it.
    bad = subprocess.run(["sudo", "-n", "ip", "netns", "exec", "omoo-dora", "tc", "qdisc", "add", "dev", "card", "root", "netem", "delay", "60ms",
                          "30ms", "loss", "8%", "duplicate", "2%"], capture_output=True, text=True, check=False)
    print(f"two computers: the line of dora is bad: {'yes' if bad.returncode == 0 else 'no, ' + bad.stderr.strip()}", flush=True)
    dora = comes("dora", 2)

    # The private network over the internet counts as another home: no choice without the switch.
    tunnel = f"100.64.77.2:{PORT}"
    now = host.do("at 100.64.77.2")
    expect("without the switch the private network is no choice", now["place"] == place, now)
    host.do("others 1")
    now = host.do("at 100.64.77.2")
    expect("with it, it is one", now["place"] == tunnel, now)
    host.do("anew 3")
    far.until("has lost the seat", lambda s: s["end"] != "-" or s["here"] == "0")
    far.stop()
    tail = comes("tail", 3, tunnel)
    now = host.do("others 0")
    expect("and with it, it goes", now["place"] == place, now)
    expect("who is in stays when the address changes", all(e.says()["cuts"] == "0" for e in (anna, dora, tail)))

    # The router gives the host another address.
    inside("host", "ip", "addr", "del", "192.168.77.2/24", "dev", "card")
    inside("host", "ip", "addr", "add", "192.168.77.22/24", "dev", "card")
    inside("host", "ip", "route", "replace", "default", "via", "192.168.77.1", "dev", "card")
    other = f"192.168.77.22:{PORT}"
    host.until("has noticed its new address", lambda s: s["place"] == other and s["moved"] == "1")
    host.do("anew 1")
    ben = comes("ben", 1, other)
    # The cable is out for a while. The second card is always there, and the game does not move to it.
    inside("host", "ip", "addr", "del", "192.168.77.22/24", "dev", "card")
    host.until("has lost its address and says so", lambda s: s["lost"] == "1")
    expect("the game did not move to the other card", host.says()["place"] == other, host.says())
    ben.stop()
    inside("host", "ip", "addr", "add", "192.168.77.22/24", "dev", "card")
    inside("host", "ip", "route", "replace", "default", "via", "192.168.77.1", "dev", "card")
    host.until("is at its address again", lambda s: s["lost"] == "0" and s["place"] == other)
    host.do("anew 1")
    comes("ben", 1, other).stop()
    for end in (anna, dora, tail, host):
        end.stop()


def main() -> int:
    ready = os.environ.get("GITHUB_ACTIONS") and sys.platform == "linux" and shutil.which("sudo")
    if not ready or subprocess.run(["sudo", "-n", "true"], capture_output=True, check=False).returncode != 0:
        print("two computers: skipped, this opens a port that others can reach: only on a machine of GitHub")
        return 77
    root = pathlib.Path(tempfile.mkdtemp(prefix="openmoo2-two-computers-"))
    take_down()
    try:
        build()
        play(root, str(pathlib.Path(sys.argv[1]).resolve()))
    finally:
        take_down()  # the programs in them have ended, or end with the job
        shutil.rmtree(root, ignore_errors=True)
    print("two computers: everything as it has to be")
    return 0


if __name__ == "__main__":
    sys.exit(main())
