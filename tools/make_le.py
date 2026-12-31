# SPDX-License-Identifier: MIT
"""Makes a smaller copy of a sample library for TommyRompler LE: every sample as Ogg Vorbis, mono where it is mono.

    python tools/make_le.py <library folder> <LE folder> [--kits-q 6] [--voices-q 4] [--mono-below -40] [--jobs n] [--keep <folder name>]

The LE folder mirrors the library: each .flac or .wav becomes an .ogg beside where it was, each .sfz is copied with its sample= paths
pointing at them, other files are copied. Run it again after the library grows: only what is new or changed is made. Files in the LE
folder that the library no longer has are removed.

Mono: a sample whose side (L-R)/2 is more than --mono-below dB under its mid (L+R)/2 is made mono, as the mid (TommyRompler plays a
mono sample on both sides). Kits (a folder under genos-sett, or a voice folder of a drum bank) get --kits-q: cymbals and hi-hats show lossy coding first (pre-echo).
--keep: what lies under a folder of this name is copied as it is, and so is an SFZ that plays from it (percussion, say).
Voices are mono (the user, 2026-12-30: heard, the width has no musical meaning): a folder named msb-lsb-program-name that is not a drum
kit is made mono, and if it was stereo its .sfz asks TommyRompler for width again (x_width, x_dimension; recipe() says which). Kits stay
stereo. What each folder got is kept in le-recipes.json; a folder whose recipe changes is made again.
--bank: for a bank of .sfz files (the GM bank, VSCO) instead of one folder per voice: every .sfz not under Drums or a --keep folder is a
voice, named by its file ("034-Electric Bass (finger)"; the number is the GM program from 1), and gets the same recipe.
Each voice that was stereo is then fitted: it and its original are rendered by rompler (--rompler; a few notes), its width is lowered
where the original was narrower (the recipe's is the most), and it is given the original's level (amplitude= in <global>).
A loop kept in a WAV ("smpl") is lost in Ogg, so the .sfz copy says it (loop_start, loop_end) before the sample.
Vorbis keeps the length to the sample (the file's last granule position), so loop points stay right; the tool checks it for every file.
"""
import argparse, concurrent.futures, json, math, os, re, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

import numpy as np

for s in (sys.stdout, sys.stderr):
    s.reconfigure(encoding="utf-8", errors="replace")

AUDIO = {".flac", ".wav"}
LOW = 0x00004000  # BELOW_NORMAL_PRIORITY_CLASS: the machine stays usable while it runs


def ffmpeg(*args, out=False):
    r = subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-y", *args], capture_output=True, creationflags=LOW if os.name == "nt" else 0)
    if r.returncode:
        raise RuntimeError(r.stderr.decode("utf-8", "replace").strip())
    return r.stdout if out else None


def frames(path):
    raw = ffmpeg("-i", str(path), "-f", "f32le", "-", out=True)
    return raw


VOICE = re.compile(r"^(\d{3})-\d{3}-(\d{3})-(.+)$")
FULL, WIDE, BRASS = (0.45, 1.0), (0.9, 0.0), (0.9, 0.15)  # (x_width, x_dimension), as the user chose them by ear (2026-12-30)
NONE = (0, 0)  # bass stays plain mono
DRUM_BANKS = (120, 126, 127)  # GM2/GS/XG drum kits: stereo, coded as kits
# stays stereo: soft by up to 5.7 dB on some keys and strengths in mono, which one level cannot mend (measured; the user, 2026-12-30)
# Marimba the same: -9 to 0 dB from key to key in mono (measured, 2026-12-31)
STEREO = {"008-000-005-DistortionGuitar", "000-000-012-Marimba"}


def recipe(folder):
    """(x_width, x_dimension) for a voice's folder; None for what is not a voice or is a drum kit: left as it is. Dimension is not for
    piano or solo instruments, only a little for brass, and bass gets nothing at all; the name decides before the program does."""
    m = VOICE.match(folder)
    if not m or int(m[1]) in DRUM_BANKS or folder in STEREO:
        return None
    program, name = int(m[2]), m[3]
    has = lambda words: re.search(words, name, re.IGNORECASE)
    if 32 <= program < 40 and not has("pad|strings|brass") or has("bass(?!oon| *clarinet|tromb|-cymbal)") and not has("pad|strings|brass"):
        return NONE
    if has("solo"):
        return WIDE
    if has("pad|strings|choir|voices|vocals|sweep|violins|violas|cellos"):
        return FULL
    if has("guitar|mandolin|banjo") and not has("bass"):
        return FULL
    if has("brass|horns(?!us)|section|saxes|woodwinds|ensemble"):
        return BRASS
    if has("piano|grand|upright|trumpet|trombone|horn|tuba|cornet|flugel|sax|oboe|clarinet|bassoon|flute|piccolo|recorder|"
           "whistle|ocarina|shakuhachi|violin|viola|cello|contrabass|harmonica|lead"):
        return WIDE
    if program < 8 or 64 <= program < 88:
        return WIDE
    return BRASS if 56 <= program < 64 else FULL


def bank_recipe(stem):
    """recipe() for an .sfz of a bank. A name without a GM number is VSCO's: ensembles, organs, harp and mallets get Dimension, the
    others are solo instruments."""
    m = re.match(r"(\d{3})-(.+)$", stem)
    if m:
        return recipe(f"000-000-{int(m[1]) - 1:03d}-{m[2]}")
    if re.search("Ens|Organ|Harp|Glockenspiel|Marimba|Xylophone|TubularBells", stem):
        return FULL
    return recipe(f"000-000-000-{stem}")


NAMED = re.compile(r"\bdefault_path=([^\r\n<]*?)(?=\s+\w+=|\s*<|\s*//|\s*$)", re.M)
REGION_SAMPLE = re.compile(r"\bsample=([^\r\n]*?\.(?:flac|wav))\b", re.IGNORECASE)


def samples_of(sfz):
    """The sample files an .sfz names."""
    text = sfz.read_text(encoding="utf-8")
    default = (NAMED.search(text) or [None, ""])[1].strip()
    return [f for f in (sfz.parent / (default + m[1].strip()).replace("\\", "/") for m in REGION_SAMPLE.finditer(text)) if f.is_file()]


def wav_loop(path):
    """(start, end) of a WAV's first "smpl" loop, or None."""
    data = path.read_bytes()
    at = 12
    while data[:4] == b"RIFF" and at + 8 <= len(data):
        size = struct.unpack("<I", data[at + 4:at + 8])[0]
        if data[at:at + 4] == b"smpl" and size >= 60 and struct.unpack("<I", data[at + 36:at + 40])[0] > 0:
            return struct.unpack("<II", data[at + 52:at + 60])
        at += 8 + size + (size & 1)
    return None


def le_sfz(sfz):
    """The text of the LE copy of an .sfz: its samples as .ogg, and the loops their WAVs held written before them."""
    text = sfz.read_text(encoding="utf-8")
    default = (NAMED.search(text) or [None, ""])[1].strip()
    has_loops = re.search(r"\bloop_?(start|end)=", text)

    def one(m):
        f = sfz.parent / (default + m[1].strip()).replace("\\", "/")
        loop = None if has_loops or f.suffix.lower() != ".wav" or not f.is_file() else wav_loop(f)
        return (f"loop_start={loop[0]} loop_end={loop[1]} " if loop else "") + m[0]
    return SAMPLE.sub(r"\1.ogg", REGION_SAMPLE.sub(one, text))


HEADERS = re.compile(r"<(global|master|group|region)>")


def with_fit(text, width, dimension, gain):
    """An LE .sfz's text with its width, Dimension and level (dB). The level is amplitude=, which the sources leave alone, in every
    <global> (a new one empties the last), or in one of its own before the first region."""
    if gain:
        amp = f" amplitude={100 * 10 ** (gain / 20):.4g}"
        if "<global>" in text:
            text = text.replace("<global>", "<global>" + amp)
        else:
            m = HEADERS.search(text)
            text = text[:m.start()] + f"<global>{amp}\n" + text[m.start():]
    if width or dimension:
        text = f"<control> x_width={width:g} x_dimension={dimension:g}\n" + text
    return text


def notes_of(sfz):
    """Four keys an .sfz has recordings for, low to high."""
    text = sfz.read_text(encoding="utf-8")
    keys = sorted({int(k) for k in re.findall(r"\b(?:pitch_keycenter|key)=(\d+)", text)}) or [48, 55, 64, 72]
    return [keys[int(q * (len(keys) - 1) + 0.5)] for q in (0.2, 0.4, 0.6, 0.8)]


def energy(rompler, sfz, mid_file, wav):
    """(mid, side) energy of the render of an .sfz."""
    r = subprocess.run([str(rompler), "render", str(sfz), str(mid_file), str(wav), "--rate", "48000"], capture_output=True,
                       creationflags=LOW if os.name == "nt" else 0)
    if r.returncode:
        raise RuntimeError((r.stdout + r.stderr).decode("utf-8", "replace").strip())
    x = np.frombuffer(ffmpeg("-i", str(wav), "-ac", "2", "-f", "f32le", "-", out=True), np.float32).reshape(-1, 2).astype(np.float64)
    wav.unlink()
    return float((((x[:, 0] + x[:, 1]) / 2) ** 2).mean()), float((((x[:, 0] - x[:, 1]) / 2) ** 2).mean())


def fit(rompler, src, dst, width, dimension, work):
    """(x_width, gain in dB) that give the LE copy of src the original's level, and no more width than it had."""
    mid_file, wav, probe = work / "n.mid", work / "n.wav", dst.with_name(dst.stem + ".fit.sfz")
    events = b"".join(b"\x00" + bytes([0x90, n, 100]) + b"\x96\x00" + bytes([0x80, n, 0]) for n in notes_of(src)) + b"\x8f\x00\xff\x2f\x00"
    mid_file.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 960) + b"MTrk" + struct.pack(">I", len(events)) + events)
    text = le_sfz(src)
    try:
        om, os_ = energy(rompler, src, mid_file, wav)
        probe.write_text(with_fit(text, width, dimension, 0), encoding="utf-8")
        m, s = energy(rompler, probe, mid_file, wav)
        if om + os_ <= 0 or m + s <= 0:
            return width, 0
        if width:
            probe.write_text(with_fit(text, 0, dimension, 0), encoding="utf-8")
            _, bare = energy(rompler, probe, mid_file, wav)
            wanted = m * os_ / max(om, 1e-20)  # the original's side for this mid
            if s > wanted and s > bare:
                part = max(wanted - bare, 0) / (s - bare)
                width = round(width * math.sqrt(part), 2)
                s = bare + (s - bare) * part
        return width, round(min(max(10 * math.log10((om + os_) / (m + s)), -6), 12), 2)
    finally:
        probe.unlink(missing_ok=True)


def was_stereo(files):
    """Whether a voice has two channels of its own: what is left of one when it is taken as the other times a gain (a mono sound panned
    to a side leaves nothing) is over -20 dB, the middle of up to six samples."""
    left = []
    for i in range(min(6, len(files))):
        f = files[int((i + 0.5) * len(files) / min(6, len(files)))]
        x = np.frombuffer(ffmpeg("-t", "5", "-i", str(f), "-ac", "2", "-f", "f32le", "-", out=True), np.float32).reshape(-1, 2).astype(np.float64)
        e = (x ** 2).sum()
        if e > 0:
            left.append(10 * np.log10(max(np.linalg.eigvalsh(x.T @ x)[0], 0) / e + 1e-30))
    return bool(left) and float(np.median(left)) > -20


def make(src, dst, quality, mono_below, voice=False):
    """Returns (mono, frames) and writes dst."""
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=channels", "-of", "csv=p=0", str(src)],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    channels = int(probe.stdout.strip() or 1)
    x = np.frombuffer(frames(src), np.float32).reshape(-1, channels).astype(np.float64)
    mono = channels == 1
    if channels == 2:
        m, s = (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2
        mono = voice or 10 * np.log10((s ** 2).mean() / max((m ** 2).mean(), 1e-20) + 1e-30) < mono_below
    # the middle; the left alone where the two sides cancel in it (more than 6 dB lost)
    mix = "0.5*c0+0.5*c1"
    if channels == 2 and mono and (m ** 2).mean() < 0.25 * (x ** 2).mean():
        mix = "c0"
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_suffix(".tmp.ogg")
    ffmpeg("-i", str(src), *(["-af", f"pan=mono|c0={mix}"] if mono and channels == 2 else []), "-c:a", "libvorbis", "-q:a", str(quality), str(tmp))
    # the length the file says (its last granule position), which a player that reads Ogg with libvorbisfile (JUCE) keeps; ffmpeg's
    # own decoders drop up to a block of the end (silence, measured), so the decoded length is no check
    dur = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=duration_ts", "-of", "csv=p=0", str(tmp)],
                         capture_output=True, text=True, encoding="utf-8", errors="replace").stdout.strip()
    got = int(dur) if dur.isdigit() else -1
    if got != len(x):
        tmp.unlink()
        raise RuntimeError(f"length {got} after coding, {len(x)} before: loop points would move")
    os.replace(tmp, dst)
    return mono


SAMPLE = re.compile(r"(\bsample=[^\n]*?)\.(flac|wav)\b", re.IGNORECASE)


def main():
    a = argparse.ArgumentParser()
    a.add_argument("library", type=Path)
    a.add_argument("le", type=Path)
    a.add_argument("--kits-q", type=float, default=6)
    a.add_argument("--voices-q", type=float, default=4)
    a.add_argument("--mono-below", type=float, default=-40)
    a.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    a.add_argument("--keep", action="append", default=[])
    a.add_argument("--bank", action="store_true")
    a.add_argument("--rompler", type=Path, default=Path(__file__).resolve().parent.parent / "build/rompler_artefacts/Release/rompler.exe")
    o = a.parse_args()

    state = o.le / "le-recipes.json"
    before = json.loads(state.read_text(encoding="utf-8")) if state.exists() else {}
    recipes, changed = {}, set()
    voices = []  # (key in le-recipes.json, its sample files, (x_width, x_dimension))
    if o.bank:
        for f in sorted(o.library.rglob("*.sfz")):
            rel = f.relative_to(o.library)
            if "Drums" not in rel.parts and not any(k in rel.parts for k in o.keep):
                used = samples_of(f)
                if used and not any(k in u.relative_to(o.library).parts for u in used for k in o.keep):
                    voices.append((rel.as_posix(), used, bank_recipe(f.stem)))
    else:
        for d in sorted(p for p in o.library.iterdir() if p.is_dir() and recipe(p.name) is not None):
            voices.append((d.name, sorted(f for f in d.rglob("*") if f.suffix.lower() in AUDIO), recipe(d.name)))
    of_file = {}  # a voice's sample or .sfz, relative to the library: the voice's key
    for key, files, width in voices:
        old = before.get(key)
        newest = max((f.stat().st_mtime for f in files), default=0)
        if old and state.stat().st_mtime >= newest:
            stereo = old["stereo"]
        else:
            stereo = was_stereo(files)
        recipes[key] = {"stereo": stereo, "width": list(width) if stereo else [0, 0]}
        if old and old["stereo"] == stereo and old["width"] == recipes[key]["width"] and state.stat().st_mtime >= newest:
            recipes[key]["fit"] = old.get("fit", {})
        for f in files:
            of_file[f.relative_to(o.library).as_posix()] = key
        if o.bank:
            of_file[key] = key
        if not old or (old["stereo"], old["width"]) != (stereo, recipes[key]["width"]):
            changed.add(key)

    def voice_of(rel):
        return of_file.get(rel.as_posix()) if o.bank else (rel.parts[0] if rel.parts[0] in recipes else None)
    print(f"{len(recipes)} voices, {sum(r['stereo'] for r in recipes.values())} of them stereo", flush=True)

    wanted, work, fits = {state}, [], []  # fits: (source .sfz, its LE copy, the voice's key)
    for f in sorted(o.library.rglob("*")):
        if not f.is_file():
            continue
        rel = f.relative_to(o.library)
        kept = any(k in rel.parts for k in o.keep)
        if f.suffix.lower() in AUDIO and not kept:
            dst = o.le / rel.with_suffix(".ogg")
            wanted.add(dst)
            if not dst.exists() or dst.stat().st_mtime < f.stat().st_mtime or voice_of(rel) in changed:
                bank = VOICE.match(rel.parts[0])
                kit = "genos-sett" in rel.parts or "Drums" in rel.parts or bool(bank) and int(bank[1]) in DRUM_BANKS
                work.append((f, dst, o.kits_q if kit else o.voices_q, voice_of(rel) is not None))
        else:
            dst = o.le / rel
            wanted.add(dst)
            if f.suffix.lower() == ".sfz" or not dst.exists() or dst.stat().st_mtime < f.stat().st_mtime:  # an .sfz is cheap: always written
                dst.parent.mkdir(parents=True, exist_ok=True)
                plays_kept = f.suffix.lower() == ".sfz" and any(
                    re.search(rf"\b(default_path|sample)={re.escape(k)}[\\/]", f.read_text(encoding="utf-8")) for k in o.keep)
                if f.suffix.lower() == ".sfz" and not kept and not plays_kept:
                    text = le_sfz(f)
                    voice = recipes.get(voice_of(rel))
                    if voice and voice["stereo"]:
                        width, dimension = voice["width"]
                        known = voice.get("fit", {}).get(rel.as_posix())
                        if known:
                            text = with_fit(text, known[0], dimension, known[1])
                        else:
                            fits.append((f, dst, voice_of(rel)))
                    dst.write_text(text, encoding="utf-8")
                else:
                    shutil.copy2(f, dst)

    print(f"{len(work)} samples to make, {o.jobs} at a time", flush=True)
    done = monos = 0
    failed = []
    with concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
        futures = {pool.submit(make, src, dst, q, o.mono_below, v): src for src, dst, q, v in work}
        for fu in concurrent.futures.as_completed(futures):
            done += 1
            try:
                monos += fu.result()
            except Exception as e:
                failed.append(f"{futures[fu]}: {e}")
            if done % 500 == 0:
                print(f"  {done}/{len(work)}", flush=True)

    print(f"{len(fits)} voices to fit", flush=True)
    if fits and not failed:
        with tempfile.TemporaryDirectory() as tmp, concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
            def one(i, src, dst, key):
                width, dimension = recipes[key]["width"]
                work_dir = Path(tmp) / str(i)
                work_dir.mkdir()
                w, gain = fit(o.rompler, src, dst, width, dimension, work_dir)
                dst.write_text(with_fit(le_sfz(src), w, dimension, gain), encoding="utf-8")
                recipes[key].setdefault("fit", {})[src.relative_to(o.library).as_posix()] = [w, gain]
            futures = {pool.submit(one, i, *v): v[0] for i, v in enumerate(fits)}
            for n, fu in enumerate(concurrent.futures.as_completed(futures), 1):
                try:
                    fu.result()
                except Exception as e:
                    failed.append(f"{futures[fu]}: {e}")
                if n % 100 == 0:
                    print(f"  {n}/{len(fits)}", flush=True)

    if not failed:
        o.le.mkdir(parents=True, exist_ok=True)
        state.write_text(json.dumps(recipes, indent=1), encoding="utf-8")

    for f in sorted(o.le.rglob("*"), reverse=True):  # what the library no longer has
        if f.is_file() and f not in wanted:
            f.unlink()
        elif f.is_dir() and not any(f.iterdir()):
            f.rmdir()

    size = lambda p: sum(f.stat().st_size for f in p.rglob("*") if f.is_file())
    print(f"made {done - len(failed)} ({monos} mono); library {size(o.library) / 2**20:.0f} MB, LE {size(o.le) / 2**20:.0f} MB")
    for f in failed:
        print("FAILED", f)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
