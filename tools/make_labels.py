#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Labels for TommyRompler's browser, from a Cakewalk instrument definition (.ins) whose names carry their category in brackets.

Usage: python tools/make_labels.py <file.ins> <labels.tsv>

- A name such as "MIDIGrand (Legacy Piano Live!)" becomes: label 0 2 2 <TAB-separated> Piano, Legacy, MIDIGrand.
  "MegaVoice Bass" is Bass, type MegaVoice; "EnsemblePart Strings S.Art!" is Ensemble, type Strings; "Drumkit Live!Drums" is Drum Kit.
- GM's 128 (bank 0/0, names without brackets) get the category of their GM family, type GM.
- Other names without a category in brackets are left out: the browser then shows such an instrument under its file's name, last.
- The labels name what the libraries have; they play nothing. Put the file in a library folder, or name it in libraries.txt.
"""
import re
import sys
from pathlib import Path

for s in (sys.stdout, sys.stderr):
    s.reconfigure(encoding="utf-8", errors="replace")

sys.path.insert(0, str(Path(__file__).parent))
from make_gm_map import read_names  # noqa: E402  (msb, lsb, program) -> "Name (Category Type)"

# the order of the browser's tabs, as a keyboard's voice buttons run; a category not here comes after them
ORDER = ["Piano", "E.Piano", "Organ", "Accordion", "A.Guitar", "E.Guitar", "Bass", "Strings", "Brass", "Woodwind", "Choir", "Synth", "Pad",
         "Percussion", "Drum Kit", "Ensemble"]
KNOWN = set(ORDER) | {"Drumkit", "DrumKit", "MegaVoice", "EnsemblePart", "EnsembleVoices", "Legacy"}


# GM's families (General MIDI 1), each to the category it belongs to: (first program, category)
GM = [(0, "Piano"), (4, "E.Piano"), (6, "Piano"), (8, "Percussion"), (16, "Organ"), (21, "Accordion"), (24, "A.Guitar"), (26, "E.Guitar"),
      (32, "Bass"), (40, "Strings"), (52, "Choir"), (55, "Strings"), (56, "Brass"), (64, "Woodwind"), (80, "Synth"), (88, "Pad"),
      (96, "Synth"), (104, "A.Guitar"), (109, "Woodwind"), (112, "Percussion"), (120, "Other")]


def gm(program):
    return [c for first, c in GM if first <= program][-1]


def label(full):
    """(category, type, name) or None."""
    m = re.match(r"(.*?)\s*\(([^()]*)\)\s*$", full)
    if not m:
        return None
    name, words = m.group(1).strip(), m.group(2).split()
    if not words or words[0] not in KNOWN:
        return None
    legacy = words[0] == "Legacy"
    if legacy:
        words = words[1:]
    if not words:
        return None
    if words[0] in ("Drumkit", "DrumKit"):
        category, kind = "Drum Kit", (" ".join(words[1:]) or "Regular").replace("Drumkit ", "")  # "Live!Drumkit SFX": Live!SFX
    elif words[0] == "MegaVoice" and len(words) > 1:
        category, kind = words[1], "MegaVoice"
    elif words[0] in ("EnsemblePart", "EnsembleVoices") and len(words) > 1:
        category, kind = "Ensemble", words[1]
    elif words[0] in ORDER:
        category, kind = words[0], " ".join(words[1:]) or "Regular"
    else:
        return None
    return category, "Legacy" if legacy else kind, name


def main(ins, out):
    rows = []
    for (msb, lsb, program), full in read_names(ins).items():
        got = label(full)
        if got is None and (msb, lsb) == (0, 0) and full.strip():  # GM's: the family's category
            got = gm(program), "GM", re.sub(r"\s*[({][^(){}]*[)}]", "", full).strip()
        if got is not None:
            category, kind, name = got
            rows.append(((msb, lsb, program), (category, kind, re.sub(r"\s*\{[^{}]*\}", "", name).strip())))  # "Violin {XG}"
    rank = {c: i for i, c in enumerate(ORDER)}
    rows.sort(key=lambda r: (rank.get(r[1][0], len(ORDER)), r[0]))
    lines = [f"# Labels for TommyRompler's browser, made by tools/make_labels.py from {Path(ins).name}. Tabs between the fields.",
             "# label <msb> <lsb> <program> <category> <type> <name>"]
    lines += [f"label {a[0]} {a[1]} {a[2]}\t{c}\t{t}\t{n}" for a, (c, t, n) in rows]
    Path(out).write_text("\n".join(lines) + "\n", encoding="utf-8")
    counts = {}
    for _, (c, _, _) in rows:
        counts[c] = counts.get(c, 0) + 1
    print(f"{len(rows)} labels: " + ", ".join(f"{c} {n}" for c, n in sorted(counts.items(), key=lambda x: rank.get(x[0], 99))))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
