# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Generates src/content/src/edition_table.inc: names, sizes and SHA-256 of the *.LBX data files of the known editions.

Only names and hashes go into the repo (CLAUDE.md rule 1). The sources are the owner's own copies and are read only:
    py -3 -I scripts/gen_edition_table.py --out src/content/src/edition_table.inc \
        cd-1.1=<dir> cd-1.30=<dir> cd-1.31=<dir> installed-1.31-en=<dir> digital-1.40b-en=<dir> digital-1.31-de=<dir> \\
        installed-1.2-en=<dir> patch-1.31-en=<zip or dir> patch-1.31-de=<zip or dir>
A source may also be an official patch archive (.zip): only its *.LBX entries are read (never executables).
The patched editions (PATCHED) need no source: they are worked out from the older edition and the patches.
The profile ids and their labels are fixed here; the order defines the bit of each profile in the mask.
"""
import argparse
import hashlib
import logging
import re
import sys
import zipfile
from pathlib import Path

log = logging.getLogger("gen_edition_table")

# id, label, language the box or store sets by default (a hint only: the text set is chosen by the executable),
# patch level of the English text files (the 1.31 CD still carries the 1.30 English string tables, issue #34), and
# whether the data is older than the official 1.31 (issue #39). New profiles go to the end: the order is the bit.
PROFILES = [
    ("cd-1.1", "Retail CD content 1.1", "en", "1.1", True),
    ("cd-1.30", "Retail CD content 1.30 (German box, all text sets)", "de", "1.30", True),
    ("cd-1.31", "Retail CD content 1.31 (French box, all text sets)", "fr", "1.30", False),
    ("installed-1.31-en", "English 1.31 install (also with the community 1.50 patch)", "en", "1.31", False),
    ("digital-1.40b-en", "GOG/Steam digital, English (1.31 data with 1.40b-era revisions)", "en", "1.31", False),
    ("digital-1.31-de", "GOG/Steam digital, German (official 1.31)", "de", "1.30", False),
    ("installed-1.2-en", "English 1.2 install (single-language, before the multilingual 1.3x data)", "en", "1.2", True),
    # Official 1.31 patch archives (issue #63): only the LBX files; a patch is a source for text files, not a game.
    ("patch-1.31-en", "Official 1.31 patch, English (LBX files)", "en", "1.31", False),
    ("patch-1.31-de", "Official 1.31 patch, German (LBX files)", "de", "", False),
    # Older editions with the official patch laid over them (issue #584): see PATCHED.
    ("cd-1.1-patched-en", "Retail CD 1.1 with the official 1.31 patch (English)", "en", "1.31", False),
    ("cd-1.30-patched-en", "Retail CD 1.30 with the official 1.31 patch (English)", "de", "1.31", False),
    ("cd-1.30-patched-de", "Retail CD 1.30 with the official 1.31 patch (German)", "de", "1.30", False),
    ("cd-1.30-patched-en-de", "Retail CD 1.30 with the official 1.31 patches (English and German)", "de", "1.31",
     False),
    ("installed-1.2-patched-en", "English 1.2 install with the official 1.31 patch (English)", "en", "1.31", False),
]

# Patched edition -> the older edition and the patches laid over it, in this order.
PATCHED = {
    "cd-1.1-patched-en": ("cd-1.1", ["patch-1.31-en"]),
    "cd-1.30-patched-en": ("cd-1.30", ["patch-1.31-en"]),
    "cd-1.30-patched-de": ("cd-1.30", ["patch-1.31-de"]),
    "cd-1.30-patched-en-de": ("cd-1.30", ["patch-1.31-en", "patch-1.31-de"]),
    "installed-1.2-patched-en": ("installed-1.2-en", ["patch-1.31-en"]),
}


def add_patched(table: dict[tuple[str, int, str], int]) -> None:
    """Sets the bits of the patched editions: the files of the older edition, replaced by those of the patches."""
    bit_of = {pid: bit for bit, (pid, *_) in enumerate(PROFILES)}

    def files_of(pid: str) -> dict[str, tuple[str, int, str]]:
        return {key[0]: key for key, mask in table.items() if mask >> bit_of[pid] & 1}

    for pid, (older, patches) in PATCHED.items():
        files = files_of(older)
        for patch in patches:
            files.update(files_of(patch))
        for key in files.values():
            table[key] |= 1 << bit_of[pid]


def sha256_file(path: Path) -> str:
    """SHA-256 of a file."""
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def lbx_files(source: Path):
    """(name, size, sha256) of every *.LBX of a folder or of a zip archive (upper-case names, base names only)."""
    if source.is_file() and source.suffix.lower() == ".zip":
        with zipfile.ZipFile(source) as z:
            for info in z.infolist():
                base = info.filename.replace("\\", "/").rsplit("/", 1)[-1]
                if base.upper().endswith(".LBX"):
                    data = z.read(info)
                    yield base.upper(), len(data), hashlib.sha256(data).hexdigest()
        return
    for p in sorted(p for p in source.iterdir() if p.is_file() and p.suffix.upper() == ".LBX"):
        yield p.name.upper(), p.stat().st_size, sha256_file(p)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--base", type=Path, help="existing table: its bits are kept for profiles without a source "
                        "(add new profiles without the old media at hand; no source at all: only the patched editions)")
    parser.add_argument("sources", nargs="*", help="<profile id>=<folder with the LBX files or a patch zip>")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    given = dict(s.split("=", 1) for s in args.sources)
    unknown = set(given) - {p[0] for p in PROFILES if p[0] not in PATCHED}
    if unknown:
        log.error("unknown profile ids %s; known: %s", sorted(unknown), [p[0] for p in PROFILES])
        return 2
    table: dict[tuple[str, int, str], int] = {}
    keep_mask = 0  # bits taken over from --base
    if args.base:
        text = args.base.read_text(encoding="utf-8")
        old_ids = re.findall(r"^//   bit \d+: ([^:]+):", text, re.M)
        if old_ids != [p[0] for p in PROFILES][:len(old_ids)]:
            log.error("the profiles of %s (%s) are not a prefix of the script's list", args.base, old_ids)
            return 2
        for i, pid in enumerate(old_ids):
            if pid not in given and pid not in PATCHED:
                keep_mask |= 1 << i
        for name, size, digest, mask in re.findall(r'\{"([A-Z0-9_]+\.LBX)", (\d+)u, "([0-9a-f]{64})", 0x([0-9a-f]+)u\}', text):
            key = (name, int(size), digest)
            table[key] = table.get(key, 0) | (int(mask, 16) & keep_mask)
        table = {k: v for k, v in table.items() if v}
    for bit, (pid, *_) in enumerate(PROFILES):
        if keep_mask >> bit & 1 or pid in PATCHED:
            continue
        if pid not in given:
            log.error("no source folder given for profile %s", pid)
            return 2
        folder = Path(given[pid])
        files = list(lbx_files(folder))
        log.info("%s: %d LBX in %s", pid, len(files), folder)
        for key in files:
            table[key] = table.get(key, 0) | (1 << bit)
    add_patched(table)
    lines = [
        "// Generated by scripts/gen_edition_table.py: names, sizes and SHA-256 of the *.LBX files of the known editions",
        "// (no game data). {name, size, sha256, mask of the profiles in which the file occurs (bit = profile index)}.",
        "// Profiles:",
    ]
    lines += [f"//   bit {i}: {pid}: {label}" for i, (pid, label, *_) in enumerate(PROFILES)]
    lines.append("// Included inside a namespace of edition.cpp.")
    older_of = {pid: PATCHED[pid][0] if pid in PATCHED else "" for pid, *_ in PROFILES}
    lines.append("constexpr ProfileRow kProfileRows[] = {")
    lines += [f'    {{"{pid}", "{label}", "{lang}", "{texts}", {"true" if pre else "false"}, "{older_of[pid]}"}},'
              for pid, label, lang, texts, pre in PROFILES]
    lines += ["};", "constexpr FileRow kFileRows[] = {"]
    for (name, size, digest), mask in sorted(table.items()):
        lines.append(f'    {{"{name}", {size}u, "{digest}", 0x{mask:x}u}},')
    lines.append("};")
    args.out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    log.info("wrote %d entries to %s", len(table), args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
