# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Puts the finished test saves beside the ones that are there (#2977). It only ever adds: a folder or a file that exists
already is left as it is, whatever it holds, and nothing is ever removed."""
import shutil
from pathlib import Path


def install(folders, index, target):
    """`folders`: folder name -> files to put into it; `index`: (name, text) of the list beside them; `target`: where.

    Returns (what was written, what was left as it is), as paths below `target`."""
    target = Path(target)
    target.mkdir(parents=True, exist_ok=True)
    written, left = [], []
    for name, files in folders.items():
        folder = target / name
        if folder.exists():
            left.append(name)
            continue
        folder.mkdir()
        for file in files:
            shutil.copy2(file, folder / Path(file).name)  # the times of the files keep the order of the list
            written.append(f'{name}/{Path(file).name}')
    title, text = index
    stem, suffix = Path(title).stem, Path(title).suffix
    place = target / title
    number = 1
    while place.exists() and place.read_text(encoding='utf-8-sig') != text:
        number += 1
        place = target / f'{stem} ({number}){suffix}'
    if place.exists():
        left.append(place.name)
    else:
        with open(place, 'x', encoding='utf-8-sig', newline='\r\n') as out:  # Notepad reads it, never over a file
            out.write(text)
        written.append(place.name)
    return written, left
