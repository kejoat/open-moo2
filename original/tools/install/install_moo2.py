#!/usr/bin/env python3
r"""Build the reference install of Master of Orion II 1.31 from the own CD content (original/cd/*.rar).

  py -3 -I original\tools\install\install_moo2.py [--verbose] [--force] [--write-manifest] [--target DIR]

What it does (details: original/tools/install/README.md, docs/re/setup.md):
  1. extracts the RAR with 7-Zip into a staging folder (never touches original/cd),
  2. selects the files of the DOS "complete install" (rules below) and generates ORIONCD.INI, LANGUAGE.INI, DIG.INI, MDI.INI,
  3. hashes everything (SHA-256) and compares with the committed manifest-1.31.sha256,
  4. writes original/install/1.31/ (default) and original/install/1.31.manifest.sha256.
Running it again verifies the existing install (no rewrite) unless --force; extra files such as saves are kept
and ignored by the check. Nothing is patched; no DOS program is run (the archive content is untrusted).
"""
import argparse
import hashlib
import logging
import re
import os
import shutil
import stat
import subprocess
import sys
import time
from pathlib import Path

log = logging.getLogger('install_moo2')

VERSION = '1.31'
EXPECTED_EXE_SHA256 = 'f9006a4e344ccdde1aa3e88c45e2ce95346129a840c4327cf89fd0fccae744f4'   # ORION2.EXE 1.31
SEVENZIP = ('7z', r'C:\Program Files\7-Zip\7z.exe', '/usr/bin/7z', '/usr/bin/7zz')

# Files of the CD root that a DOS install does not need: Windows installer/autorun parts, the Win95 build, icons,
# the Windows-format readmes. Everything else is copied: the DOS installer's "complete install" copies all LBX
# including every language set (verified 2026-12-13: its sizes match, see docs/re/setup.md).
EXCLUDE_FILES = re.compile(
    r'(?i)^(_inst32i\.ex_|_isuser\.dll|_setup\.(dll|lib)|arun\..*|autorun\.inf|dsetup.*\.dll|install\.exe|'
    r'setup\.(exe|dbg|ins|pkg)|stsetup\.dll|uninst\.exe|tengame\.ini|.*\.ico|orion95\.exe|smackw32\.dll|'
    r'(leaesto|liesmch|lisez|readmei)w\.txt)$')

# Generated files, byte-identical to what the DOS installer and SETSOUND.EXE write (verified 2026-12-13 in headless
# DOSBox: SB16 auto-detection gives IRQ/DMA -1 = "take them from the BLASTER variable", music = SB16 FM via SBPRO2.MDI).
# ORIONCD.INI: the CD path; the installer writes "D:\" padded with NULs to 50 bytes, here the install folder itself
# (".\", as the digital release does) so no CD is needed (verified: game boots to the main menu).
# LANGUAGE.INI: a digit and a NUL, the installer wrote "2" for its French version; 0 = English (hypothesis, tested).
ORIONCD_INI = b'.\\'
LANGUAGE_INI = b'0\x00'
DIG_INI = (';\r\n;Miles Design Audio Interface Library V3.02 of 18-Jan-95\r\n;\r\n\r\n'
           'DEVICE      Creative Labs Sound Blaster 16 or AWE32\r\nDRIVER      SB16.DIG\r\nIO_ADDR     220h\r\n'
           'IRQ         -1\r\nDMA_8_BIT   -1\r\nDMA_16_BIT  -1\r\n').encode('ascii')
MDI_INI = (';\r\n;Miles Design Audio Interface Library V3.02 of 18-Jan-95\r\n;\r\n\r\n'
           'DEVICE      Creative Labs Sound Blaster(TM) 16\r\nDRIVER      SBPRO2.MDI\r\nIO_ADDR     220h\r\n'
           'IRQ         -1\r\nDMA_8_BIT   -1\r\nDMA_16_BIT  -1\r\n').encode('ascii')
GENERATED = {'ORIONCD.INI': ORIONCD_INI, 'LANGUAGE.INI': LANGUAGE_INI, 'DIG.INI': DIG_INI, 'MDI.INI': MDI_INI}


def find_root() -> Path:
    """Main repo folder = first parent holding original/cd (a worktree has no cd/, game data stays in the main repo)."""
    for p in Path(__file__).resolve().parents:
        if (p / 'original' / 'cd').is_dir():
            return p
    sys.exit('no parent folder of this script contains original/cd: run it from the main repo C:\\Repository\\game-moo2')


def find_7z() -> str:
    for c in SEVENZIP:
        found = shutil.which(c) or (c if Path(c).is_file() else None)
        if found:
            return found
    sys.exit('7-Zip not found (tried ' + ', '.join(SEVENZIP) + '): install 7-Zip system-wide')


def rmtree(path: Path):
    """rmtree that also removes the read-only files the RAR extracts."""
    def onexc(func, p, exc):
        os.chmod(p, stat.S_IWRITE)
        func(p)
    shutil.rmtree(path, onexc=onexc)


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def select(stage: Path) -> list[Path]:
    """Files of the DOS install: CD root files without the exclusion rules."""
    out = []
    for p in sorted(stage.iterdir(), key=lambda q: q.name.upper()):
        if not p.is_file():
            continue            # DIRECTX, FUNSTUFF, TEN: Windows only
        if EXCLUDE_FILES.match(p.name):
            log.debug('skip (windows/installer part): %s', p.name)
        else:
            out.append(p)
    return out


def read_manifest(path: Path) -> dict[str, str]:
    m = {}
    for n, line in enumerate(path.read_text(encoding='ascii').splitlines(), 1):
        if not line.strip() or line.startswith('#'):
            continue
        parts = line.split('  ', 1)
        if len(parts) != 2 or not re.fullmatch(r'[0-9a-f]{64}', parts[0]):
            sys.exit(f'{path}:{n}: bad manifest line {line!r} (expected "<sha256>  <name>")')
        m[parts[1]] = parts[0]
    return m


def write_manifest(path: Path, m: dict[str, str]):
    lines = [f'# SHA-256 of the files of the {VERSION} reference install (sha256sum format, names relative to the install)']
    lines += [f'{h}  {n}' for n, h in sorted(m.items(), key=lambda kv: kv[0].upper())]
    path.write_text('\n'.join(lines) + '\n', encoding='ascii', newline='\n')


def compare(want: dict[str, str], got: dict[str, str], what: str) -> list[str]:
    errs = [f'missing in {what}: {n}' for n in sorted(want.keys() - got.keys())]
    errs += [f'unexpected in {what}: {n}' for n in sorted(got.keys() - want.keys())]
    errs += [f'hash differs in {what}: {n} (expected {want[n][:12]}..., got {got[n][:12]}...)'
             for n in sorted(want.keys() & got.keys()) if want[n] != got[n]]
    return errs


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-v', '--verbose', action='count', default=0)
    ap.add_argument('--force', action='store_true', help='rewrite the install files even if they already match')
    ap.add_argument('--write-manifest', action='store_true',
                    help='(re)write the committed manifest from this CD (only when the file set rules changed)')
    ap.add_argument('--target', type=Path, help='install folder (default <repo>/original/install/1.31)')
    a = ap.parse_args()
    logging.basicConfig(level=[logging.WARNING, logging.INFO, logging.DEBUG][min(a.verbose, 2)],
                        format='%(levelname)s: %(message)s')
    root = find_root()
    here = Path(__file__).resolve().parent
    committed = here / f'manifest-{VERSION}.sha256'
    target = (a.target or root / 'original' / 'install' / VERSION).resolve()
    stage = root / 'local' / 'tmp' / 'install-stage'
    rars = sorted((root / 'original' / 'cd').glob('*.rar'))
    if len(rars) != 1:
        sys.exit(f'expected exactly one .rar in {root / "original" / "cd"}, found {len(rars)}: {[r.name for r in rars]}')

    t0 = time.monotonic()
    if stage.exists():
        rmtree(stage)
    stage.mkdir(parents=True)
    log.info('extracting the archive in original/cd')
    r = subprocess.run([find_7z(), 'x', '-y', '-bso0', '-bsp0', f'-o{stage}', str(rars[0])], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f'7-Zip failed ({r.returncode}) on {rars[0]}: {r.stderr.strip() or r.stdout.strip()}')
    files = select(stage)
    if not any(p.name.upper() == 'ORION2.EXE' for p in files):
        sys.exit(f'ORION2.EXE not found in {stage}: not the expected CD content')
    got = {p.name: sha256(p) for p in files}
    for name, data in GENERATED.items():
        got[name] = hashlib.sha256(data).hexdigest()
    if got['ORION2.EXE'] != EXPECTED_EXE_SHA256:
        sys.exit(f'ORION2.EXE SHA-256 {got["ORION2.EXE"]} differs from the 1.31 reference {EXPECTED_EXE_SHA256}')
    log.info('%d files selected (%d from the CD + %d generated)', len(got), len(files), len(GENERATED))

    if a.write_manifest:
        write_manifest(committed, got)
        print(f'wrote {committed} ({len(got)} files)')
    if not committed.exists():
        sys.exit(f'{committed} missing: run once with --write-manifest to create it')
    errs = compare(read_manifest(committed), got, 'extracted set')
    if errs:
        sys.exit('the CD content does not match the committed manifest:\n  ' + '\n  '.join(errs[:20]) +
                 f'\n({len(errs)} differences; after changing the selection rules use --write-manifest)')

    have = {}
    if target.is_dir():
        have = {n: sha256(target / n) for n in got if (target / n).is_file()}
    if not a.force and have == got:
        print(f'install {target} already matches the manifest ({len(got)} files): nothing to do')
    else:
        if a.force or have:
            log.info('rewriting %s (%d of %d files differ or are missing)', target, len(got.keys() - have.keys()) + sum(
                1 for n in have if have[n] != got[n]), len(got))
        target.mkdir(parents=True, exist_ok=True)
        for p in files:
            dest = target / p.name
            if dest.exists():
                os.chmod(dest, stat.S_IWRITE)
            shutil.copy2(p, dest)                   # keeps the archive's file times
            os.chmod(dest, stat.S_IWRITE | stat.S_IREAD)    # the RAR marks files read-only
        for name, data in GENERATED.items():
            (target / name).write_bytes(data)
    # verify what is on disk now, independent of how it got there
    final = {n: sha256(target / n) for n in got if (target / n).is_file()}
    errs = compare(got, final, f'install {target}')
    if errs:
        sys.exit('verification failed:\n  ' + '\n  '.join(errs[:20]))
    write_manifest(target.parent / f'{VERSION}.manifest.sha256', final)
    rmtree(stage)
    print(f'OK: {target} ({len(final)} files, manifest verified, {time.monotonic() - t0:.0f} s)')


if __name__ == '__main__':
    main()
