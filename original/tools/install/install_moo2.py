#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Build the reference install of Master of Orion II 1.31 from the own CD content (original/cd/*.rar).

  py -3 -I original\tools\install\install_moo2.py [--language en|de|fr|it|es] [--english-data DIR|--german-data DIR|--v140-data DIR] [--compare-source] [--verbose] [--force] [--write-manifest] [--target DIR]

What it does (details: original/tools/install/README.md, docs/re/setup.md):
  1. extracts the RAR with 7-Zip into a staging folder (never touches original/cd),
  2. selects the files of the DOS "complete install" (rules below) and generates ORIONCD.INI, DIG.INI, MDI.INI (+ LANGUAGE.INI for fr),
  3. sets the text language: the language is a 1-byte default compiled into ORION2.EXE (2 places) and a string table size check, see the comment at LANGUAGES;
     with --english-data (GOG/Steam folder) en is the EXACT English 1.31 install (language bytes only + 13 hash-verified files of that source), see README.md;
     for every language but the CD's own (fr) the EXE is patched (2 language bytes + the expected size of the string table) and the unmodified CD EXE is kept as ORION2.EXE.orig,
  4. hashes everything (SHA-256) and compares with the committed manifest-1.31-<language>.sha256,
  5. writes original/install/1.31-<language>/ (default) and original/install/1.31-<language>.manifest.sha256.
With --german-data DIR (a German GOG installation folder, read only) the exact German 1.31 install is built from that
folder instead (no CD needed, no patch: its Orion2.exe is the official German 1.31 build, see docs/re/setup.md).
Without it `--language de` builds the interim variant "de-interim" (CD EXE patched), which is not an exact install.
With --v140-data DIR (an English GOG/Steam installation folder, read only) the community 1.40b23 build as those stores
ship it is installed into original/install/1.40b23-en/ (comparison build for issue #26, never a reference: see
docs/re/fixes-140b23.md): the folder's DOS game files unchanged, config files generated as for 1.31.
Running it again verifies the existing install (no rewrite) unless --force; extra files such as saves are kept
and ignored by the check. No DOS program is run (the archive content is untrusted).
"""
import argparse
import hashlib
import logging
import re
import os
import shutil
import stat
import struct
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
# LANGUAGE.INI: a digit and a NUL; the French-box installer wrote "2". It has NO effect on the text language (verified
# 2026-12-13, docs/re/setup.md) and an English install from the same build family has none, so it is written for fr only.
ORIONCD_INI = b'.\\'
LANGUAGE_INI_FR = b'2\x00'
DIG_INI = (';\r\n;Miles Design Audio Interface Library V3.02 of 18-Jan-95\r\n;\r\n\r\n'
           'DEVICE      Free_research Labs Sound Blaster 16 or AWE32\r\nDRIVER      SB16.DIG\r\nIO_ADDR     220h\r\n'
           'IRQ         -1\r\nDMA_8_BIT   -1\r\nDMA_16_BIT  -1\r\n').encode('ascii')
MDI_INI = (';\r\n;Miles Design Audio Interface Library V3.02 of 18-Jan-95\r\n;\r\n\r\n'
           'DEVICE      Free_research Labs Sound Blaster(TM) 16\r\nDRIVER      SBPRO2.MDI\r\nIO_ADDR     220h\r\n'
           'IRQ         -1\r\nDMA_8_BIT   -1\r\nDMA_16_BIT  -1\r\n').encode('ascii')

# Text language (verified 2026-12-13, docs/re/setup.md). ORION2.EXE selects it with a byte (global at DS:0x21cae) whose
# default is set by `mov byte [..], N` at two places; the CD (French box) ships N=2. The English 1.31 EXE of an English
# install differs from the CD EXE in exactly these two bytes (value 0); the German-box 1.30 EXE has 1 at its analogue.
# Index order = order of the font names / string-table table in the EXE: en, de, fr, es, it (1.30 table order checked
# against that build's own files). There are no Polish files on the CD, so no 'pl'.
# Second place that matters: right after reading the language the EXE copies a per-language record (file name, expected
# record size of the string table H?STRNGS.LBX, a count) and stops with "H?STRNGS.LBX [entry 0] has an incorrect record
# size" if the file differs. The French-box CD ships French strings that match its EXE, but its E/G/S/I tables are the
# older 1.30 ones (other sizes), so for these languages the expected size is set to the size of the CD's own table.
LANGUAGES = {'en': 0, 'de': 1, 'fr': 2, 'es': 3, 'it': 4}
CD_LANGUAGE = 'fr'
STRINGS_LETTER = {'en': 'E', 'de': 'G', 'fr': 'F', 'es': 'S', 'it': 'I'}
LANG_PATCH_OFFSETS = (615156, 1048607)      # file offsets of the language byte immediates (CD value 2)
SIZE_TABLE_OFFSET = 1048252                 # u32 expected record size of language 0; one 24-byte entry per language
SIZE_TABLE_STRIDE = 24
# Exact install (issue #21): the English 1.31 release is the CD's EXE with ONLY the two language bytes at 0 (SHA-256 below,
# identical to the EXE of an installed English 1.31 game) plus these files of an English 1.31 data source (a GOG or Steam
# installation of the digital release carries them; the tool takes nothing else from it: 8 other files of that source
# are 1.40b-era data and differ from the 1.31 release, see docs/re/setup.md). Hashes verified 2026-12-13 against the
# digital release and the English 1.31 installed game (comparison only).
EXPECTED_EN_EXE_SHA256 = '4e11be14217b4aafa1839f333bf5eba037f98b0c44e9e4752c96c464c260419f'
_DIPLOMS = '69f0c918b5d00e8557f3174f667126744dd4bdda7674d14ccafe2f10357af4a0'
_EVENTMS = '93cdf2af27d8b2af88c6fafd777cac8eeecc40ae160c83570aca0bd23f3cdb62'
ENGLISH_SOURCE_FILES = {
    'DIPLOMSF.LBX': _DIPLOMS, 'DIPLOMSG.LBX': _DIPLOMS, 'DIPLOMSS.LBX': _DIPLOMS,      # English texts in the F/G/S slots
    'EVENTMSF.LBX': _EVENTMS, 'EVENTMSG.LBX': _EVENTMS, 'EVENTMSS.LBX': _EVENTMS,
    'HELP.LBX': '78f8f0b6b6d05426de5b36116fbc8d1e4863305ad3fb659ae0ad3d3bbe83d7dd',
    'HESTRNGS.LBX': 'a3193f56d12ae512ab8a78cc50aba9df44d6d614a4cc23b14ec7b9f1b09cbf30',   # 1.31 table, 13521-byte records
    'IFONTS.LBX': 'd7c892ebfa7f127baf3135da630d57189460bb3263a2082a2aec33388daf4a9b',
    'WARNING.LBX': 'ca4b3df8e37b8e5b7708de74958711bb79434c1aa57cd1684b1cc2db7e8d4ca7',
    'INSTALL.LBX': '29455bbf6e4cbb11fd9747419e876d5d32a04b180f5e791b56c8f8735268e1b5',   # installer data, English version
    'FILEDATA.LBX': '68cf8a0177cff4c5c64051067bf6ab56fc02f7f6e2995584c3a760bc7b795314',   # installer data, English version
    'README.TXT': 'bd6e43b6bf7453408db84178229ccb35779f8143884c71edeaf39ef1f8ca139f',
}
# The CD's complete install also holds the files of the other box languages; an English install (the installed English
# 1.31 game, the digital release) has none of them, only README.TXT, and never loads them with language 0. Dropped for
# the exact English install (the other languages' readmes, string tables, fonts, help, credits and menu sets).
ENGLISH_DROP = ('LEAESTO.TXT LIESMCHD.TXT LISEZ.TXT READMEI.TXT DIPLOMSI.LBX EVENTMSI.LBX ESTRFREN.LBX ESTRGERM.LBX '
                'ESTRITAL.LBX ESTRPOLI.LBX ESTRSPAN.LBX FONTSF.LBX FONTSG.LBX FONTSI.LBX FONTSS.LBX FRECRDTS.LBX '
                'FRESKLLS.LBX FRETECD.LBX FRE_HELP.LBX GERCRDTS.LBX GERSKLLS.LBX GERTECD.LBX GER_HELP.LBX HERODATF.LBX '
                'HERODATG.LBX HERODATI.LBX HERODATS.LBX HFSTRNGS.LBX HGSTRNGS.LBX HISTRNGS.LBX HSSTRNGS.LBX ITACRDTS.LBX '
                'ITASKLLS.LBX ITATECD.LBX ITA_HELP.LBX MAINFREN.LBX MAINGERM.LBX MAINITAL.LBX MAINSPAN.LBX RSTRING1.LBX '
                'RSTRING2.LBX RSTRING3.LBX RSTRING4.LBX RSTRINGS.LBX SIMTEX.LBX SPACRDTS.LBX SPASKLLS.LBX SPATECD.LBX '
                'SPA_HELP.LBX').split()
EXACT_SOURCES = {'en': ENGLISH_SOURCE_FILES}      # language -> known files of its 1.31 data source (de: whole folder, see below)

# Exact German 1.31 (issue #22): the German GOG folder holds a separately compiled German 1.31 EXE (same size and LE
# layout as the CD EXE, language byte 1 at 615156, matching 1.31 German string table of 15617 bytes).
GERMAN_EXE_SHA256 = 'e38efc2765caf45670f1574cab000c3700577d3f3fa5f73781563163a764a829'
LANGUAGE_INI_DE = b'1\x00'                  # as in the German source
# Store/launcher parts of a GOG/Steam folder (on top of EXCLUDE_FILES). The small config files are generated like
# for every other install (the store's DIG/MDI select MT-32 music).
STORE_EXCLUDE = re.compile(
    r'(?i)^(goggame.*|goglog\.ini|gog\.ico|support\.ico|unins000.*|connect\.bat|dosboxmoo2.*\.conf|manual\.pdf|'
    r'gameuxinstallhelper\.dll|webcache\.zip|'
    r'.*\.lnk|dig\.ini|mdi\.ini|orioncd\.ini|language\.ini)$')
CD_EXPECTED_SIZES = {'en': 13521, 'de': 15617, 'fr': 16525, 'es': 15592, 'it': 14031}   # constants in the CD EXE

# Community build 1.40b23 (issue #26): the English digital releases ship this EXE ("Ver 1.40b23"); installed only as a
# comparison build next to the 1.31 references. Same file selection as the German store folder, nothing patched.
V140_VERSION = '1.40b23'
V140_EXE_SHA256 = '7ae2ac2e5904ca330009af2827279d889906b0b9b7a8854c38eb707a56e955b5'


def generated_files(lang: str, exact_de: bool) -> dict[str, bytes]:
    """Files the original installer would write itself (configuration), per language."""
    g = {'ORIONCD.INI': ORIONCD_INI, 'DIG.INI': DIG_INI, 'MDI.INI': MDI_INI}
    if lang == CD_LANGUAGE:
        g['LANGUAGE.INI'] = LANGUAGE_INI_FR
    elif exact_de:
        g['LANGUAGE.INI'] = LANGUAGE_INI_DE
    return g


def strings_record_size(stage: Path, lang: str) -> int:
    """Record size of the single entry of the CD's H?STRNGS.LBX (LBX: u16 count, u16 magic, u32 flags, offsets; entry =
    u16 records, u16 record size, data)."""
    f = next((p for p in stage.iterdir() if p.name.upper() == f'H{STRINGS_LETTER[lang]}STRNGS.LBX'), None)
    if f is None:
        sys.exit(f'H{STRINGS_LETTER[lang]}STRNGS.LBX not found in {stage}: not the expected CD content')
    d = f.read_bytes()
    first = struct.unpack_from('<I', d, 8)[0]
    return struct.unpack_from('<H', d, first + 2)[0]


def patch_language(exe: bytes, lang: str, record_size: int) -> bytes:
    """The CD EXE with the language byte at both places and the string table size of that language adapted; stops
    if the CD EXE is not the expected one."""
    out = bytearray(exe)
    for off in LANG_PATCH_OFFSETS:
        if out[off] != LANGUAGES[CD_LANGUAGE]:
            sys.exit(f'ORION2.EXE byte at offset {off} is {out[off]}, expected {LANGUAGES[CD_LANGUAGE]}: not the 1.31 CD EXE')
        out[off] = LANGUAGES[lang]
    for l, idx in LANGUAGES.items():
        off = SIZE_TABLE_OFFSET + SIZE_TABLE_STRIDE * idx
        if struct.unpack_from('<I', out, off)[0] != CD_EXPECTED_SIZES[l]:
            sys.exit(f'ORION2.EXE string table size for {l} at offset {off} is {struct.unpack_from("<I", out, off)[0]}, '
                     f'expected {CD_EXPECTED_SIZES[l]}: not the 1.31 CD EXE')
    struct.pack_into('<I', out, SIZE_TABLE_OFFSET + SIZE_TABLE_STRIDE * LANGUAGES[lang], record_size)
    return bytes(out)


def language_exe(exe: bytes, lang: str) -> bytes:
    """CD EXE with only the two language bytes changed (the exact install; no size table patch)."""
    out = bytearray(exe)
    for off in LANG_PATCH_OFFSETS:
        if out[off] != LANGUAGES[CD_LANGUAGE]:
            sys.exit(f'ORION2.EXE byte at offset {off} is {out[off]}, expected {LANGUAGES[CD_LANGUAGE]}: not the 1.31 CD EXE')
        out[off] = LANGUAGES[lang]
    return bytes(out)


def index_source(src: Path) -> dict[str, list[Path]]:
    """Upper-case file name -> paths in a game folder (root first, up to 3 levels: a Steam/GOG layout may nest it)."""
    if not src.is_dir():
        sys.exit(f'data source {src} is not a folder')
    idx: dict[str, list[Path]] = {}
    for p in sorted(src.rglob('*'), key=lambda q: (len(q.parts), str(q).upper())):
        if p.is_file() and len(p.relative_to(src).parts) <= 3:
            idx.setdefault(p.name.upper(), []).append(p)
    return idx


def pick_source_files(src: Path, known: dict[str, str]) -> dict[str, Path]:
    """The files of `known` from the source, each with the expected SHA-256 (stops naming the values otherwise)."""
    idx, out, errs = index_source(src), {}, []
    for name, want in known.items():
        cands = idx.get(name, [])
        if not cands:
            errs.append(f'{name} not found under {src}')
            continue
        for c in cands:
            if sha256(c) == want:
                out[name] = c
                break
        else:
            errs.append(f'{name}: SHA-256 {sha256(cands[0])} ({cands[0]}) differs from the expected 1.31 {want}')
    if errs:
        sys.exit('the data source is not the expected 1.31 game folder:\n  ' + '\n  '.join(errs))
    return out


def compare_source(cd_files: list[Path], src: Path):
    """--compare-source: list the files of the source that differ from the CD (to build a known-hash list)."""
    cd = {p.name.upper(): p for p in cd_files}
    print('name  CD size  source size  source sha256')
    for name, paths in sorted(index_source(src).items()):
        if name in cd and sha256(cd[name]) != sha256(paths[0]):
            print(f'{name}  {cd[name].stat().st_size}  {paths[0].stat().st_size}  {sha256(paths[0])}')


def find_root() -> Path:
    """Main repo folder = first parent holding original/cd (a worktree has no cd/, game data stays in the main repo)."""
    for p in Path(__file__).resolve().parents:
        if (p / 'original' / 'cd').is_dir():
            return p
    sys.exit('no parent folder of this script contains original/cd: run it from the main repo C:\\Repository\\game-moo2')


def find_7z() -> str:
    """Path of 7-Zip; exits when it is not installed."""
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
    """SHA-256 of a file."""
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


def select_store_folder(src: Path) -> dict[str, Path]:
    """Files of the DOS install from a GOG/Steam folder: root files without store parts, names upper-cased."""
    out = {}
    for p in sorted(src.iterdir(), key=lambda q: q.name.upper()):
        if not p.is_file():
            continue            # DOSBOX, __support, cloud_saves: store parts
        if EXCLUDE_FILES.match(p.name) or STORE_EXCLUDE.match(p.name):
            log.debug('skip (store/windows part): %s', p.name)
        else:
            out[p.name.upper()] = p
    return out


def read_manifest(path: Path) -> dict[str, str]:
    """Reads a manifest in sha256sum format."""
    m = {}
    for n, line in enumerate(path.read_text(encoding='ascii').splitlines(), 1):
        if not line.strip() or line.startswith('#'):
            continue
        parts = line.split('  ', 1)
        if len(parts) != 2 or not re.fullmatch(r'[0-9a-f]{64}', parts[0]):
            sys.exit(f'{path}:{n}: bad manifest line {line!r} (expected "<sha256>  <name>")')
        m[parts[1]] = parts[0]
    return m


def write_manifest(path: Path, m: dict[str, str], lang: str, variant: str, version: str = VERSION):
    """Writes a manifest, sorted by file name."""
    lines = [f'# SHA-256 of the files of the {version} install, language {lang}, {variant} (sha256sum format, names relative to the install)']
    lines += [f'{h}  {n}' for n, h in sorted(m.items(), key=lambda kv: kv[0].upper())]
    path.write_text('\n'.join(lines) + '\n', encoding='ascii', newline='\n')


def compare(want: dict[str, str], got: dict[str, str], what: str) -> list[str]:
    """Differences between two manifests as readable lines."""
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
    ap.add_argument('--english-data', type=Path, metavar='DIR',
                    help='English 1.31 data source (GOG or Steam install folder): gives the exact English install (--language en)')
    ap.add_argument('--compare-source', action='store_true',
                    help='only list the files of --english-data that differ from the CD, then exit')
    ap.add_argument('-l', '--language', choices=sorted(LANGUAGES), default='en', help='text language (default en)')
    ap.add_argument('--german-data', type=Path, metavar='DIR',
                    help='German GOG installation folder (read only): builds the exact German 1.31 install from it (implies -l de)')
    ap.add_argument('--v140-data', type=Path, metavar='DIR',
                    help='English GOG/Steam installation folder (read only): installs its community 1.40b23 build into '
                         'original/install/1.40b23-en (comparison build, implies -l en)')
    ap.add_argument('--target', type=Path, help='install folder (default <repo>/original/install/1.31-<language>)')
    a = ap.parse_args()
    logging.basicConfig(level=[logging.WARNING, logging.INFO, logging.DEBUG][min(a.verbose, 2)],
                        format='%(levelname)s: %(message)s')
    root = find_root()
    here = Path(__file__).resolve().parent
    exact_de = bool(a.german_data)
    v140 = bool(a.v140_data)
    if sum(map(bool, (a.german_data, a.english_data, a.v140_data))) > 1:
        sys.exit('--german-data, --english-data and --v140-data cannot be combined')
    if v140 and a.language != 'en':
        sys.exit(f'--v140-data installs the English 1.40b23 build only (got --language {a.language})')
    lang = 'de' if exact_de else a.language
    if a.english_data and lang != 'en' and not a.compare_source:
        sys.exit(f'--english-data is only used with --language en (got {lang})')
    source_dir = a.english_data if lang == 'en' else None
    exact = exact_de or v140 or (bool(source_dir) and not a.compare_source)
    variant = 'community build as shipped' if v140 else 'official' if lang == CD_LANGUAGE else 'exact' if exact else 'interim'
    version = V140_VERSION if v140 else VERSION
    if not exact and lang != CD_LANGUAGE and not a.compare_source:
        log.warning('INTERIM install, language %s: ORION2.EXE gets the language bytes AND a patched string-table size, and '
                    'the H%sSTRNGS.LBX table is the CD\'s older 1.30 one. This is NOT the original %s install%s',
                    lang, STRINGS_LETTER[lang], lang,
                    ' (pass --english-data <GOG/Steam folder> for the exact one)' if lang == 'en' else
                    ' (pass --german-data <German GOG folder> for the exact one)' if lang == 'de' else '')
    committed = here / f'manifest-{version}-{lang}{"" if exact or lang == CD_LANGUAGE else "-interim"}.sha256'
    # the interim CD-patched German install must not share the exact one's folder
    folder = f'{version}-{lang}' + ('-interim' if lang == 'de' and variant == 'interim' else '')
    target = (a.target or root / 'original' / 'install' / folder).resolve()
    stage = root / 'local' / 'tmp' / 'install-stage'
    t0 = time.monotonic()
    if exact_de or v140:
        gdir = (a.german_data or a.v140_data).resolve()
        opt, want, what = (('--german-data', GERMAN_EXE_SHA256, 'the German 1.31 reference') if exact_de else
                           ('--v140-data', V140_EXE_SHA256, 'the 1.40b23 build of the English digital releases'))
        if not gdir.is_dir():
            sys.exit(f'{opt} {gdir} is not a folder')
        src = select_store_folder(gdir)
        if 'ORION2.EXE' not in src:
            sys.exit(f'Orion2.exe not found in {gdir}: not a GOG/Steam installation folder of the game')
        files = list(src.items())
        got = {n: sha256(p) for n, p in files}
        if got['ORION2.EXE'] != want:
            sys.exit(f'Orion2.exe SHA-256 {got["ORION2.EXE"]} differs from {what} {want}')
        generated = generated_files(lang, exact_de)
    else:
        rars = sorted((root / 'original' / 'cd').glob('*.rar'))
        if len(rars) != 1:
            sys.exit(f'expected exactly one .rar in {root / "original" / "cd"}, found {len(rars)}: {[r.name for r in rars]}')
        if stage.exists():
            rmtree(stage)
        stage.mkdir(parents=True)
        log.info('extracting the archive in original/cd')
        r = subprocess.run([find_7z(), 'x', '-y', '-bso0', '-bsp0', f'-o{stage}', str(rars[0])], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f'7-Zip failed ({r.returncode}) on {rars[0]}: {r.stderr.strip() or r.stdout.strip()}')
        files = [(p.name, p) for p in select(stage)]
        if not any(n.upper() == 'ORION2.EXE' for n, _ in files):
            sys.exit(f'ORION2.EXE not found in {stage}: not the expected CD content')
        got = {n: sha256(p) for n, p in files}
        if got['ORION2.EXE'] != EXPECTED_EXE_SHA256:
            sys.exit(f'ORION2.EXE SHA-256 {got["ORION2.EXE"]} differs from the 1.31 reference {EXPECTED_EXE_SHA256}')
        if a.compare_source:
            if not a.english_data:
                sys.exit('--compare-source needs --english-data')
            compare_source([p for _, p in files], a.english_data)
            rmtree(stage)
            return
        generated = generated_files(lang, False)       # name -> bytes, written as is
        exe_path = next(p for n, p in files if n.upper() == 'ORION2.EXE')
        if exact:
            # only the two language bytes; the language-dependent files come from the data source (hash-verified)
            cd_exe = exe_path.read_bytes()
            new_exe = language_exe(cd_exe, lang)
            if hashlib.sha256(new_exe).hexdigest() != EXPECTED_EN_EXE_SHA256:
                sys.exit(f'English EXE SHA-256 {hashlib.sha256(new_exe).hexdigest()} differs from the English 1.31 {EXPECTED_EN_EXE_SHA256}')
            generated['ORION2.EXE.orig'] = cd_exe
            generated['ORION2.EXE'] = new_exe
            src_files = pick_source_files(source_dir, EXACT_SOURCES[lang])
            drop = {n.upper() for n in ENGLISH_DROP}
            files = [(n, src_files.get(n.upper(), p)) for n, p in files if p is not exe_path and n.upper() not in drop]
            got = {n: sha256(p) for n, p in files}
            log.info('exact %s install: %d files from the data source %s', lang, len(src_files), source_dir)
        elif lang != CD_LANGUAGE:
            # patched EXE replaces the CD one; the unmodified CD EXE stays next to it (patch rule of CLAUDE.md)
            cd_exe = exe_path.read_bytes()
            generated['ORION2.EXE.orig'] = cd_exe
            generated['ORION2.EXE'] = patch_language(cd_exe, lang, strings_record_size(stage, lang))
            files = [(n, p) for n, p in files if p is not exe_path]
            del got['ORION2.EXE']
    for name, data in generated.items():
        got[name] = hashlib.sha256(data).hexdigest()
    log.info('variant %s: %d files (%d from the source + %d generated)', variant, len(got), len(files), len(generated))

    if a.write_manifest:
        write_manifest(committed, got, lang, variant, version)
        print(f'wrote {committed} ({len(got)} files)')
    if not committed.exists():
        sys.exit(f'{committed} missing: run once with --write-manifest to create it')
    errs = compare(read_manifest(committed), got, 'extracted set')
    if errs:
        sys.exit('the source content does not match the committed manifest:\n  ' + '\n  '.join(errs[:20]) +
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
        for name, p in files:
            dest = target / name
            if dest.exists():
                os.chmod(dest, stat.S_IWRITE)
            shutil.copy2(p, dest)                   # keeps the archive's file times
            os.chmod(dest, stat.S_IWRITE | stat.S_IREAD)    # the RAR marks files read-only
        for name, data in generated.items():
            if (target / name).exists():
                os.chmod(target / name, stat.S_IWRITE)
            (target / name).write_bytes(data)
    # verify what is on disk now, independent of how it got there
    final = {n: sha256(target / n) for n in got if (target / n).is_file()}
    errs = compare(got, final, f'install {target}')
    if errs:
        sys.exit('verification failed:\n  ' + '\n  '.join(errs[:20]))
    write_manifest(target.parent / f'{folder}.manifest.sha256', final, lang, variant, version)
    if stage.exists():
        rmtree(stage)
    print(f'OK: {target} ({len(final)} files, manifest verified, {time.monotonic() - t0:.0f} s)')


if __name__ == '__main__':
    main()
