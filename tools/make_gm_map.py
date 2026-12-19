# SPDX-License-Identifier: MIT
"""Writes library/gm-discord.tsv: every GM program and kit from the Discord SFZ GM Bank, under the addresses an arranger style uses.

Usage: python tools/make_gm_map.py <voices.ins>

- Bank MSB 0 (GM, XG) and 104 (the arranger keyboard's own voices) keep GM's program numbers: program N plays the bank's program N.
- Bank MSB 8 (Mega Voices) numbers its voices otherwise: each is given the GM program of its kind, read from its name and category in the
  user's voice list (a Cakewalk .ins; bank = MSB * 128 + LSB). A stop-gap until the voices are sampled.
- Lines whose instrument is one of the bank's placeholders (a sine: 118 of 128 programs and 9 of 10 kits, 2026-12) are left out;
  FluidR3_GM (library/gm-0-fluid.tsv, written here too) plays those addresses.
- Drums: the GM kits for MSB 0 only. Yamaha's kits (126, 127) come from sampled kits; the library falls back to those, not to these.
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_fluid_map  # noqa: E402
from make_gm_pack import placeholder  # noqa: E402

for stream in (sys.stdout, sys.stderr):
    stream.reconfigure(encoding="utf-8", errors="replace")

ROOT = Path(__file__).resolve().parent.parent
BANK = "../../../../ext/Discord-SFZ-GM-Bank/Discord GM"  # from library/, beside the instruments' folder
KITS = [(0, 7, "001-Standard Kit"), (8, 15, "009-Room Kit"), (16, 23, "017-Power Kit"), (24, 24, "025-Electronic Kit"),
        (25, 25, "026-TR-808 Kit"), (26, 31, "027-TR-909 Kit"), (32, 39, "033-Jazz Kit"), (40, 47, "041-Brush Kit"),
        (48, 55, "049-Orchestra Kit"), (56, 56, "057-SFX Kit"), (57, 127, "001-Standard Kit")]
BROKEN = {111: 64}  # Shanai's files name no samples in this bank: the soprano sax stands in


def read_names(path):
    """{(msb, lsb, program): name} from a Cakewalk .ins: Patch[bank]=section, then the sections' "n=name" lines."""
    sections, current, banks = {}, None, {}
    for line in Path(path).read_text(encoding="cp1252", errors="replace").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            current = line[1:-1]
            sections.setdefault(current, {})
            continue
        m = re.match(r"Patch\[(\d+)\]=(.+)", line)
        if m:
            banks.setdefault(int(m.group(1)), m.group(2).strip())
            continue
        m = re.match(r"(\d+)=(.+)", line)
        if current is not None and m:
            sections[current][int(m.group(1))] = m.group(2).strip()
    return {(bank // 128, bank % 128, pc): name for bank, section in banks.items() for pc, name in sections.get(section, {}).items()}


# (words in the category, words in the name, GM program); the first that fits wins
RULES = [
    ("bass", "fretless", 35), ("bass", "slap", 36), ("bass", "pick", 34), ("bass", "acoustic|upright|wood", 32), ("bass", "synth", 38), ("bass", "", 33),
    ("a.guitar", "nylon|flamenco|spanish|classic|ukulele|uklele", 24), ("a.guitar", "", 25),
    ("e.guitar", "jazz", 26), ("e.guitar", "mute", 28), ("e.guitar", "overdrive|crunch", 29), ("e.guitar", "distortion|heavy|rock|lead", 30),
    ("e.guitar", "", 27),
    ("e.piano", "clavi", 7), ("e.piano", "dx|fm|crystal", 5), ("e.piano", "", 4),
    ("organ", "church|pipe", 19), ("organ", "rock|prog", 18), ("organ", "", 16),
    ("piano", "", 0),
    ("strings", "pizz", 45), ("strings", "trem", 44), ("strings", "violin|fiddle", 40), ("strings", "cello", 42), ("strings", "", 48),
    ("choir", "hoo|doo|ooh|oo", 53), ("choir", "", 52),
    ("brass", "pop ?horn|section|brass", 61), ("brass", "trombone", 57), ("brass", "mute", 59), ("brass", "trumpet", 56), ("brass", "horn", 60), ("brass", "", 61),
    ("woodwind", "tenor|sax ?section", 66), ("woodwind", "alto", 65), ("woodwind", "bari", 67), ("woodwind", "soprano", 64),
    ("woodwind", "flute", 73), ("woodwind", "clarinet", 71), ("woodwind", "oboe", 68), ("woodwind", "", 66),
    ("accordion", "", 21), ("harmonica", "", 22), ("pad", "", 89), ("synth", "", 81),
    ("percussion", "vibe", 11), ("percussion", "marimba", 12), ("percussion", "harp", 46), ("percussion", "timpani", 47), ("percussion", "", 11),
]


def gm_program(name):
    m = re.search(r"\(([^)]*)\)", name)
    category = (m.group(1) if m else "").lower()
    plain = name.split("(")[0].lower()  # the words in the name, not in its category
    for cat, words, program in RULES:
        if cat in category and (not words or re.search(words, plain)):
            return program
    return None


def main(ins):
    files = {int(p.name[:3]) - 1: p.name for p in (ROOT / "library" / BANK / "Melodic").glob("[0-9][0-9][0-9]-*.sfz")}
    assert len(files) == 128, f"{len(files)} programs found under {BANK}/Melodic"
    names = read_names(ins)
    out = ["# The Discord SFZ General MIDI Bank (CC0 and CC BY, each instrument's licence in its .sfz;",
           "# github.com/sfzinstruments/Discord-SFZ-GM-Bank), a stop-gap for what is not sampled yet. Written by tools/make_gm_map.py.",
           f"$GM = {BANK}", ""]
    for program in range(128):
        p = BROKEN.get(program, program)
        out.append(f"melodic 0 * {program}\t$GM/Melodic/{files[p]}")
        out.append(f"melodic 104 * {program}\t$GM/Melodic/{files[p]}")
    out.append("")
    out.append("# Mega Voices (bank MSB 8), by their kind")
    unplaced = []
    for (msb, lsb, pc), name in sorted(names.items()):
        if msb != 8:
            continue
        program = gm_program(name)
        if program is None:
            unplaced.append(name)
            continue
        # keys 0-95: a Mega Voice keeps its noises (strums, slides, fret noise) above, which a GM instrument would play as notes
        keys = "\tkeys 0-95" if "MegaVoice" in name else ""  # Mega Voices only: bank 8 has pianos too, whose top octave is music
        out.append(f"melodic 8 {lsb} {pc}\t$GM/Melodic/{files[BROKEN.get(program, program)]}{keys}\t# {name}")
    out.append("")
    for low, high, kit in KITS:
        out.append(f"drums 0 * {low}-{high}\t$GM/Drums/{kit}.sfz" if low != high else f"drums 0 * {low}\t$GM/Drums/{kit}.sfz")
    # FluidR3_GM under every address; then the bank's placeholders (a sine where the instrument is not made yet) left out here
    make_fluid_map.main(out)
    bank = (ROOT / "library" / BANK).resolve()
    out = [line for line in out if not ((m := re.match(r"^(melodic|drums)\s.*?\$GM/([^\t#]+?\.sfz)", line)) and placeholder(bank / m[2]))]
    (ROOT / "library" / "gm-discord.tsv").write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"library/gm-discord.tsv: {len(out)} lines; Mega Voices with no kind: {', '.join(unplaced) or 'none'}")


if __name__ == "__main__":
    main(sys.argv[1])
