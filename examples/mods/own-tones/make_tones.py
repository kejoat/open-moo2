# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Makes the three WAV files of the example mod out of sine waves (#1883); no recording is in them.
Run: python make_tones.py [FOLDER]    FOLDER = where `sounds` and `music` go, else beside this script
"""
import argparse
import math
import struct
import wave
from pathlib import Path

RATE = 44100


def write(path: Path, channels: int, frames: list[tuple[float, ...]]) -> None:
    """The frames, each from -1 to 1, as a WAV file with 16 bit."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as out:
        out.setnchannels(channels)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(b"".join(struct.pack("<h", round(32767 * v)) for frame in frames for v in frame))


def tick(pitch: float, seconds: float = 0.06) -> list[tuple[float, ...]]:
    """A short tone that dies away."""
    count = round(seconds * RATE)
    return [(0.6 * math.exp(-n / count * 6) * (1 - n / count) * math.sin(2 * math.pi * pitch * n / RATE),)
            for n in range(count)]


def chords() -> list[tuple[float, ...]]:
    """Three chords of four seconds. Each begins and ends in silence, so the piece loops without a crack."""
    out: list[tuple[float, ...]] = []
    count = 4 * RATE
    for pitches in ((220.0, 277.2, 329.6), (196.0, 246.9, 293.7), (174.6, 220.0, 261.6)):
        for n in range(count):
            swell = math.sin(math.pi * n / count) ** 2 / (2 * len(pitches))
            waves = [math.sin(2 * math.pi * p * n / RATE) for p in pitches]
            out.append((swell * (waves[0] + waves[1] + 0.5 * waves[2]), swell * (waves[0] + 0.5 * waves[1] + waves[2])))
    return out


def main() -> None:
    """Writes the files."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("folder", nargs="?", type=Path, default=Path(__file__).resolve().parent)
    folder = parser.parse_args().folder
    write(folder / "sounds" / "click.wav", 1, tick(1200.0))
    write(folder / "sounds" / "button.wav", 1, tick(700.0, 0.09))
    write(folder / "music" / "ship-design.wav", 2, chords())
    print(f"three files in {folder}")


if __name__ == "__main__":
    main()
