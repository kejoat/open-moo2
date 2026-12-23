# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Hooks into the AI message chooser of the headless original (1.31 English), issue #125.

Counting stubs (REST memory PUT, free conventional memory 0x90000+) at the call sites of the turn path to the AI wishes
(chooser entry, per-pair checks, wish routine, gate), a log of the pair indices, the message byte per pair after the wish
step and snapshots of the player table + random state + globals at the chooser entry and exit. The numbers come from the
player's own running game: keep dumps in git-ignored folders (local/tmp/). Used by wish_live.py."""
import struct
DC, DD = 0x224000, 0x21E000
def u32(x): return struct.pack('<I', x & 0xFFFFFFFF)
STUB, CNT = 0x90000, 0x91000
IDX, RING = 0x91F00, 0x92000
FORCE = []
SNAP1, SNAP2, MSG = 0x93000, 0x9A000, 0x91E00
def snap_code(dst):
    """Machine code that copies the records and the generator state to dst."""
    c = b'\x60\x8b\x35' + u32(0x18FF98 + DD) + b'\xbf' + u32(dst) + b'\xb9' + u32(4692)
    c += b'\x8b\x06\x89\x07\x83\xc6\x04\x83\xc7\x04\x49\x75\xf3'
    c += b'\xa1' + u32(0x3CFE34) + b'\xa3' + u32(dst + 0x5000) + b'\xa1' + u32(0x18AFD8 + DD) + b'\xa3' + u32(dst + 0x5004)
    c += b'\xa1' + u32(0x191CB0 + DD) + b'\xa3' + u32(dst + 0x5008) + b'\xa1' + u32(0x1920E2 + DD) + b'\xa3' + u32(dst + 0x500C) + b'\x61'
    return c
MSGCODE = (b'\x50\x52\x0f\xbf\xc1\x69\xc0\xa9\x0e\x00\x00\x03\x05' + u32(0x18FF98 + DD) + b'\x0f\xbf\xd6\x01\xd0\x8a\x80\x57\x06\x00\x00'
           + b'\x0f\xbf\xd1\xc1\xe2\x03\x53\x0f\xbf\xde\x01\xda\x5b\x88\x82' + u32(MSG) + b'\x5a\x58')
# (name, site, displaced length, kind)
HOOKS = [('entry', 0x4EB0F, 5, 'call'), ('pair_contact', 0x4EB49, 7, 'raw'), ('after_ctl_i', 0x4EB60, 7, 'raw'), ('after_elim', 0x4EB87, 7, 'raw'), ('after_treaty', 0x4EBA3, 6, 'raw'), ('mode_check', 0x4EBCA, 8, 'raw'),
         ('war_talk', 0x4EF7B, 5, 'call'), ('wish_call', 0x4EFE7, 5, 'call'), ('gate_call', 0x501F6, 5, 'call'),
         ('gate_ret', 0x501FB, 5, 'raw'), ('after_wish', 0x4EFEC, 9, 'raw'), ('post', 0x137B5, 5, 'call')]
def install(i):
    """Writes the stubs and patches the hooked call sites of the running game."""
    code = bytearray(); patches = []
    for k, (name, site, n, kind) in enumerate(HOOKS):
        la = site + DC
        orig = i.mem(la, n)
        e = STUB + len(code)
        code += b'\x9c\xff\x05' + u32(CNT + 4 * k)       # pushfd; inc [cnt]
        body = (b'\xc1\xe0\x03\x05' + u32(RING) + b'\x89\xc2\x66\xc7\x02' + struct.pack('<H', k) + b'\x66\x89\x4a\x02\x66\x89\x72\x04\xff\x05' + u32(IDX))
        code += b'\x50\x52\xa1' + u32(IDX) + b'\x3d' + u32(200) + b'\x73' + bytes([len(body)]) + body + b'\x5a\x58'
        if name == 'gate_ret':
            code += b'\xa3' + u32(CNT + 0x80)             # mov [..],eax
        if name == 'entry':
            for a in FORCE: code += b'\xc6\x05' + u32(a) + b'\x01'
        if name == 'entry': code += snap_code(SNAP1)
        if name == 'post': code += snap_code(SNAP2)
        if name == 'after_wish': code += MSGCODE
        code += b'\x9d'
        if kind == 'call':
            tgt = la + 5 + struct.unpack('<i', orig[1:5])[0]
            code += b'\xe8' + struct.pack('<i', tgt - (STUB + len(code) + 5))
        else:
            code += orig
        code += b'\xe9' + struct.pack('<i', (la + n) - (STUB + len(code) + 5))
        patches.append((la, e, n))
    i.put(CNT, bytes(0x100)); i.put(IDX, bytes(4)); i.put(MSG, bytes(64)); i.put(STUB, bytes(code))
    for la, e, n in patches:
        i.put(la, b'\xe9' + struct.pack('<i', e - (la + 5)) + b'\x90' * (n - 5))
def counts(i):
    """Calls counted per hook, and the second counter."""
    return {h[0]: int.from_bytes(i.mem(CNT + 4 * k, 4), 'little') for k, h in enumerate(HOOKS)}, int.from_bytes(i.mem(CNT + 0x80, 4), 'little')
def setup(i, press):
    """Sets up the case: every computer empire has met the human and gets the given pressure against them."""
    base = int.from_bytes(i.mem(0x18FF98 + DD, 4), 'little'); n = int.from_bytes(i.mem(0x191998 + DD, 2), 'little')
    rd = lambda p, off, k=1: i.mem(base + p * 0xEA9 + off, k)
    ctl = [rd(p, 0x28)[0] for p in range(n)]; h = ctl.index(100)
    for p in range(n):
        if p == h: continue
        i.put(base + p * 0xEA9 + 0x584 + h, bytes([1])); i.put(base + h * 0xEA9 + 0x584 + p, bytes([1]))
        i.put(base + p * 0xEA9 + 0x617 + h, bytes([0x20]))
        i.put(base + p * 0xEA9 + 0x817 + 2 * h, press.to_bytes(2, 'little'))
    return base, n, h, rd
