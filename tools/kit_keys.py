# SPDX-License-Identifier: MIT
"""Which keys of which drum kits the arranger styles play, and the GM key (GM2: 27-87) that stands in for each.

Usage: python tools/kit_keys.py <sampled kits folder> <out.tsv> <styles folder>...

- Styles: every file a style can be (.sty .prs .sst ...) under the folders, one copy of each (by content), every section, every channel
  whose bank MSB is 126 or 127. Read only; nothing of them is written but counts.
- Key names: from the sampled kits' SFZ (sample names NN-KEY-Name-...-kKKK-...); a kit not sampled takes the names of the sampled one
  with the same MSB and program (an older or newer version of it); else, at MSB 127, XG's standard names.
- The table: per kit and key, the notes and styles, the GM key, how close it is (same: the same instrument; near: a stand-in; no: none;
  ?: not known), and the part: kit (a drum kit's own pieces: kick, snare, toms, hi-hat, cymbals) or perc (everything else).
  A host can play the kit pieces on any GM-mapped drum instrument and the rest on a percussion kit.
"""
import hashlib
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

for stream in (sys.stdout, sys.stderr):
    stream.reconfigure(encoding="utf-8", errors="replace")

EXT = {".sty", ".prs", ".sst", ".bcs", ".pcs", ".fps", ".pst", ".scs"}
KIT_PIECES = {28, 31, 33, 34, 35, 36, 37, 38, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 55, 57, 59}


def parse(data):
    i = data.find(b"MTrk"); tpq = struct.unpack(">H", data[12:14])[0]; n = struct.unpack(">I", data[i+4:i+8])[0]; d = data[i+8:i+8+n]; p = 0; t = 0; run = 0; out = []
    def var():
        nonlocal p; v = 0
        while True:
            b = d[p]; p += 1; v = v << 7 | b & 127
            if b < 128: return v
    while p < len(d):
        t += var(); b = d[p]
        if b == 255:
            k = d[p+1]; p += 2; m = var(); out.append((t, 255, k, d[p:p+m])); p += m; continue
        if b in (240, 247):
            p += 1; m = var(); out.append((t, b, 0, d[p:p+m])); p += m; continue
        if b >= 128: run = b; p += 1
        m = 1 if run >> 4 in (12, 13) else 2; out.append((t, run, *d[p:p+m])); p += m
    return tpq, out
def sections(tpq, ev):
    marks = [(e[0], e[3].decode("latin1").strip()) for e in ev if e[1] == 255 and e[2] == 6] + [(ev[-1][0], "")]
    tempo = next((int.from_bytes(e[3], "big") for e in ev if e[1] == 255 and e[2] == 0x51), 500000)
    return marks, 60e6 / tempo
def patches(ev, until):
    pat = {}; bank = {}
    for e in ev:
        if e[0] > until: break
        if e[1] >> 4 == 11 and e[2] in (0, 32): bank.setdefault(e[1] & 15, [0, 0])[e[2] == 32] = e[3]
        if e[1] >> 4 == 12: pat[e[1] & 15] = (*bank.get(e[1] & 15, [0, 0]), e[2])
    return pat
XG = {13: "Surdo Mute", 14: "Surdo Open", 15: "Hi Q", 16: "Whip Slap", 17: "Scratch Push", 18: "Scratch Pull", 19: "Finger Snap", 20: "Click Noise",
      21: "Metronome Click", 22: "Metronome Bell", 23: "Seq Click L", 24: "Seq Click H", 25: "Brush Tap", 26: "Brush Swirl", 27: "Brush Slap",
      28: "Brush Tap Swirl", 29: "Snare Roll", 30: "Castanet", 31: "Snare Soft", 32: "Sticks", 33: "Kick Soft", 34: "Open Rim Shot",
      35: "Kick Tight", 36: "Kick", 37: "Side Stick", 38: "Snare", 39: "Hand Clap", 40: "Snare Tight", 41: "Floor Tom L", 42: "Hi-Hat Closed",
      43: "Floor Tom H", 44: "Hi-Hat Pedal", 45: "Low Tom", 46: "Hi-Hat Open", 47: "Mid Tom L", 48: "Mid Tom H", 49: "Crash Cymbal 1",
      50: "High Tom", 51: "Ride Cymbal 1", 52: "Chinese Cymbal", 53: "Ride Cymbal Cup", 54: "Tambourine", 55: "Splash Cymbal", 56: "Cowbell",
      57: "Crash Cymbal 2", 58: "Vibraslap", 59: "Ride Cymbal 2", 60: "Bongo H", 61: "Bongo L", 62: "Conga H Mute", 63: "Conga H Open",
      64: "Conga L", 65: "Timbale H", 66: "Timbale L", 67: "Agogo H", 68: "Agogo L", 69: "Cabasa", 70: "Maracas", 71: "Samba Whistle H",
      72: "Samba Whistle L", 73: "Guiro Short", 74: "Guiro Long", 75: "Claves", 76: "Wood Block H", 77: "Wood Block L", 78: "Cuica Mute",
      79: "Cuica Open", 80: "Triangle Mute", 81: "Triangle Open", 82: "Shaker", 83: "Jingle Bell", 84: "Bell Tree"}

RULES = [
    (r"djembe|cajon|udu|darbuk|doumbek|tabla|taiko|dhol|bendir|\briq\b|kanjira|davul|duhulla|katem|frame.?drum|repinique|caixa|pandeiro|tamborim|berimbau|kalimba", None, "no"),
    (r"vocal|voice|beatbox|ad.?lib|yeah|hey|scream|laugh|breath", None, "no"),
    (r"loop", None, "no"),
    (r"surdo.*(mute|close)", 86, "same"), (r"surdo", 87, "same"),
    (r"scratch.*(pull|l\b|low)", 30, "same"), (r"scratch", 29, "same"),
    (r"brush|swirl|vintage.?(tap|slap)", 38, "near"),
    # rim and stick words before the plain ones: "no-Rim" is a snare, "Open-Rim" a rim shot, "Side-Stick" not sticks
    (r"tambourine.?stick", 54, "near"),
    (r"no.?rim", 38, "same"),
    (r"open.?rim|rim.?shot|rimshot", 40, "near"),
    (r"side.?stick|cross.?stick|rim.?click|rim-real", 37, "same"),
    (r"stick.?count|count|sticks?\b|stick-real|stick click", 31, "same"),
    (r"metronome.*bell|seq click h", 34, "near"), (r"metronome|click", 33, "near"),
    (r"hi.?q", 27, "same"), (r"whip", 28, "same"),
    (r"finger.?snap|\\bsnap\\b", 39, "near"),
    (r"castanet", 85, "same"),
    (r"\brim\b", 37, "same"),
    (r"snare.*(roll)", 38, "near"), (r"snare.*(soft|ghost)", 40, "near"), (r"snare", 38, "same"),
    (r"gran.?cassa|thump", 36, "near"),
    (r"kick|bass.?drum|\bbd\b", 36, "same"),
    (r"hi.?hat.*pedal.*splash|pedal.*splash", 46, "near"), (r"hi.?hat.*pedal|pedal.*hi.?hat|foot", 44, "same"),
    (r"hi.?hat.*(open|edge-(50|75|99)|half)", 46, "same"), (r"hi.?hat", 42, "same"),
    (r"china|chinese", 52, "same"), (r"splash", 55, "same"),
    (r"ride.*(cup|bell)", 53, "same"), (r"ride", 51, "same"),
    (r"crash.*2|crash.*-2", 57, "same"), (r"crash|cymbal|piatti", 49, "same"),
    (r"floor|tom.*(1|l\b|low)", 41, "same"), (r"tom.*(2)", 43, "same"), (r"tom.*(3)", 45, "same"), (r"tom.*(4)", 47, "same"),
    (r"tom.*(5|h\b|high)", 48, "same"), (r"tom", 45, "same"),
    (r"tambourine|tamb", 54, "same"), (r"chabell|cha.?bell|cowbell", 56, "same"),
    (r"vibra.?slap", 58, "same"),
    (r"bongo.*(lo|low|l\b)", 61, "same"), (r"bongo", 60, "same"),
    (r"conga.*(lo|low|l\b)|tumba", 64, "same"), (r"conga.*(mute|tip|close|heel|slap.?mute)", 62, "same"), (r"conga|quinto", 63, "same"),
    (r"timbale.*(lo|low|l\b)", 66, "same"), (r"timbale|paila", 65, "same"),
    (r"agogo.*(lo|low|l\b)", 68, "same"), (r"agogo", 67, "same"),
    (r"cabasa|afuche", 69, "same"), (r"shekere|ganza", 69, "near"), (r"maraca", 70, "same"), (r"shaker|caxixi|egg|chocalho", 82, "same"),
    (r"whistle", 71, "same"), (r"guiro.*(long)", 74, "same"), (r"guiro|guira|scraper", 73, "same"),
    (r"clave", 75, "same"), (r"temp.?block|temple|wood.?block|block|jam.?block", 76, "same"),
    (r"cuica.*(mute)", 78, "same"), (r"cuica", 79, "same"),
    (r"triangle.*(mute|close)", 80, "same"), (r"triangle", 81, "same"),
    (r"jingle|sleigh", 83, "same"), (r"bell.?tree|wind.?chime|chime|mark.?tree", 84, "same"),
    (r"palmas", 39, "near"), (r"clap", 39, "same"),
    (r"reverse|noise|sfx|zap|laser|explos|gun|siren|phone|door|car\b|train|wind|rain|thunder|applause|bird|dog|heart|fret|guitar|orch|stab", None, "no"),
]


BRUSH = r"brush|swirl|vintage.?(tap|slap)"


def grade(name):
    low = name.lower().replace("_", " ")
    brushed = re.search(BRUSH, low) is not None
    for pattern, key, g in RULES:
        if pattern == BRUSH:
            continue
        if re.search(pattern, low):
            # a brush stroke plays the drum or cymbal it is on, but no GM kit has brushes: near at best
            return key, ("near" if brushed and g == "same" else g)
    return (38, "near") if brushed else (None, "?")


def key_names(folder):
    names = defaultdict(dict)
    for d in folder.iterdir():
        m = re.match(r"(\d{3})-(\d{3})-(\d{3})-(.+)", d.name)
        sfz = next(d.glob("*.sfz"), None) if d.is_dir() else None
        if not m or not sfz:
            continue
        kit = (int(m[1]), int(m[2]), int(m[3]))
        names[kit]["_name"] = m[4]
        for r in re.finditer(r"lokey=(\d+).*?sample=(\S+)", sfz.read_text(encoding="utf-8", errors="replace")):
            n = re.match(r"\d+-\d+-(.+?)-k\d{3}-", Path(r[2]).name)
            if n:
                names[kit].setdefault(int(r[1]), n[1])
    return names


def main():
    kits_root, out, roots = Path(sys.argv[1]), Path(sys.argv[2]), [Path(a) for a in sys.argv[3:]]
    names = key_names(kits_root)
    seen, count = set(), 0
    notes = defaultdict(lambda: defaultdict(int))
    used = defaultdict(lambda: defaultdict(set))
    for f in (f for root in roots for f in sorted(root.rglob("*"))):
        if f.suffix.lower() not in EXT or not f.is_file():
            continue
        data = f.read_bytes()
        digest = hashlib.sha1(data).hexdigest()
        if digest in seen:
            continue
        seen.add(digest)
        try:
            tpq, ev = parse(data)
            marks, _ = sections(tpq, ev)
        except Exception:
            continue
        count += 1
        sid = f.stem.split(".")[0].lower()
        for a, b in zip(marks, marks[1:]):
            for ch, kit in patches(ev, a[0]).items():
                if kit[0] not in (126, 127):
                    continue
                for e in ev:
                    if a[0] <= e[0] < b[0] and e[1] == 144 + ch and e[3] > 0:
                        notes[kit][e[2]] += 1
                        used[kit][e[2]].add(sid)

    def source(kit):
        if kit in names:
            return kit
        return next((k for k in names if k[0] == kit[0] and k[2] == kit[2]), None)

    lines = ["msb\tlsb\tprogram\tkit\tkey\tname\tnotes\tstyles\tgm_key\tgrade\tpart"]
    for kit in sorted(notes, key=lambda k: -sum(notes[k].values())):
        src = source(kit)
        kitname = names[src]["_name"] if src else ""
        for key, n in sorted(notes[kit].items(), key=lambda kv: -kv[1]):
            name = (names[src].get(key) if src else None) or (XG.get(key) if kit[0] == 127 else None)
            gm, g = grade(name) if name else (None, "?")
            part = "kit" if gm in KIT_PIECES else "perc"
            lines.append(f"{kit[0]}\t{kit[1]}\t{kit[2]}\t{kitname}\t{key}\t{name or ''}\t{n}\t{len(used[kit][key])}\t{gm or ''}\t{g}\t{part}")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{count} styles, {len(notes)} kits, {len(lines) - 1} keys -> {out}")
    wanted(out)


def wanted(table: Path):
    """drum-sounds-wanted.tsv beside the table: every named sound GM has no stand-in for, or only a near one, by notes; the
    articulation suffixes and numbers taken off, so one sound on several kits is one line."""
    rows = [dict(zip(lines[0].split("\t"), line.split("\t"))) for lines in [table.read_text(encoding="utf-8").splitlines()]
            for line in lines[1:]]
    total = sum(int(r["notes"]) for r in rows)
    want = defaultdict(lambda: [0, 0, set(), set(), set()])
    for r in rows:
        if r["grade"] not in ("no", "near") or not r["name"]:
            continue
        base = re.sub(r"-v?\d+$", "", re.sub(r"-(PP|AF|BR|PD|VO|SC|RD|AC)$", "", r["name"]))
        w = want[base]
        w[0] += int(r["notes"]); w[1] = max(w[1], int(r["styles"])); w[2].add(f'{r["msb"]}/{r["lsb"]}/{r["program"]}')
        w[3].add(r["grade"]); w[4].add(r["gm_key"])
    out = ["sound\tgrade\tnotes\tshare\tstyles (most on one kit)\tkits\tGM stand-in today"]
    for name, (n, styles, kits, grades, gm) in sorted(want.items(), key=lambda kv: -kv[1][0]):
        out.append(f"{name}\t{'/'.join(sorted(grades))}\t{n}\t{100 * n / total:.2f} %\t{styles}\t{len(kits)}\t{' '.join(sorted(k for k in gm if k))}")
    (table.parent / "drum-sounds-wanted.tsv").write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
