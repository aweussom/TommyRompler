# SPDX-License-Identifier: MIT
"""Writes library/gm-0-fluid.tsv: FluidR3_GM (Frank Wen, MIT) at every address of the Discord map as make_gm_map.py makes it (before
it leaves the placeholders out), with the same GM program. make_gm_map.py calls it; run alone, it reads library/gm-discord.tsv, which
no longer names the placeholders' addresses: then the Fluid map would lose them.

Usage: python tools/make_fluid_map.py

The maps are read in name order and a later one wins: this one (gm-0-...) comes first, so it plays what the Discord bank and VSCO do not
have. The Discord bank has only 10 of GM's 128 instruments and one of its kits; the rest are placeholders that play a sine
(make_gm_pack.py leaves those lines out of the shipped library). Each line keeps the Discord line's address and takes the GM program
from the Discord file's number (001 is program 0), at banks 0 and 104 from the address itself; drums take bank 128.
"""
import re
import sys
from pathlib import Path

for stream in (sys.stdout, sys.stderr):
    stream.reconfigure(encoding="utf-8", errors="replace")

ROOT = Path(__file__).resolve().parent.parent
LINE = re.compile(r"^(melodic|drums)(\s+\S+\s+\S+\s+\S+)\s+\$GM/(Melodic|Drums)/(\d{3})-[^\t#]*?\.sfz\s*(keys \S+)?\s*(#.*)?$")


def main(discord_lines=None):
    out = ["# FluidR3_GM, the Fluid (R3) SoundFont: Copyright (c) 2000-2002, 2008 Frank Wen, MIT licence (COPYING.txt beside it).",
           "# Fetched from Debian's fluid-soundfont-gm while building (tools/make_gm_pack.py); nothing of it is in this repository.",
           "# Under every address of gm-discord.tsv; read first, so the Discord bank and VSCO win where they have the real instrument.",
           "# Written by tools/make_fluid_map.py.",
           "$FLUID = ../../../../ext/fluidr3", ""]
    count = 0
    for line in discord_lines or (ROOT / "library" / "gm-discord.tsv").read_text(encoding="utf-8").splitlines():
        m = LINE.match(line)
        if not m:
            continue
        kind, address, folder, number, keys, comment = m.groups()
        program = int(number) - 1
        msb, _, prog = address.split()
        if kind == "melodic" and msb in ("0", "104") and prog.isdigit():
            program = int(prog)  # GM's own number: where the Discord bank lends another instrument (Shanai), Fluid has the real one
        bank = 128 if folder == "Drums" else 0
        out.append(f"{kind}{address}\t$FLUID/FluidR3_GM.sf2@{bank}/{program}" + (f"\t{keys}" if keys else "") + (f"\t{comment}" if comment else ""))
        count += 1
    (ROOT / "library" / "gm-0-fluid.tsv").write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
    print(f"{count} addresses")


if __name__ == "__main__":
    main()
