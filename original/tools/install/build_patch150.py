# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Build original/install/1.50-en = the 1.31-en install plus the community 1.50/1.51 patch (manual install).

Usage: py -3 -I original/tools/install/build_patch150.py --zip <MOO2-1.51.zip> [--force] [-v]

The package is only read as data: its `patch/` directory is copied over a copy of the 1.31-en install (what the
package's documented manual install does). No package program is run; its GUI installers are never extracted.
The result is checked against the committed manifest `manifest-patch-1.51.sha256` (the patch files only).
"""
import argparse
import hashlib
import logging
import shutil
import sys
import zipfile
from pathlib import Path

log = logging.getLogger("build_patch150")
REPO = Path(__file__).resolve().parents[3]
ZIP_SHA256 = "dd30d7d5fe67e74e845b8f47cefdb858364bfadc5952922dc88dbd43748c171e"
PREFIX = "MOO2-1.51/patch/"
MANIFEST = Path(__file__).with_name("manifest-patch-1.51.sha256")


def main():
    """Copies the 1.31 install and unpacks the patch over it."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--zip", type=Path, required=True)
    ap.add_argument("--base", type=Path, default=REPO / "original/install/1.31-en")
    ap.add_argument("--target", type=Path, default=REPO / "original/install/1.50-en")
    ap.add_argument("--force", action="store_true", help="replace an existing target folder")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    h = hashlib.sha256(a.zip.read_bytes()).hexdigest()
    if h != ZIP_SHA256:
        sys.exit(f"{a.zip}: SHA-256 {h} differs from the expected package {ZIP_SHA256}")
    if not a.base.is_dir():
        sys.exit(f"base install {a.base} missing: run install_moo2.py first")
    if a.target.exists():
        if not a.force:
            sys.exit(f"{a.target} exists (use --force to replace it)")
        shutil.rmtree(a.target)
    shutil.copytree(a.base, a.target)
    lines = []
    with zipfile.ZipFile(a.zip) as z:
        for info in sorted(z.infolist(), key=lambda i: i.filename):
            n = info.filename
            if info.is_dir() or not n.startswith(PREFIX):
                continue
            rel = n[len(PREFIX):]
            if ".." in rel.split("/"):
                sys.exit(f"unsafe path in package: {n}")
            dest = a.target / rel
            if dest.exists():
                sys.exit(f"{rel}: patch file would overwrite an install file (not expected)")
            dest.parent.mkdir(parents=True, exist_ok=True)
            data = z.read(info)
            dest.write_bytes(data)
            lines.append(f"{hashlib.sha256(data).hexdigest()} *{rel}")
    text = "\n".join(lines) + "\n"
    if MANIFEST.exists():
        if MANIFEST.read_text() != text:
            sys.exit(f"patch files differ from {MANIFEST.name}")
        log.info("%d patch files match %s", len(lines), MANIFEST.name)
    else:
        MANIFEST.write_text(text)
        log.info("wrote %s (%d files)", MANIFEST.name, len(lines))
    log.info("built %s", a.target)


if __name__ == "__main__":
    main()
