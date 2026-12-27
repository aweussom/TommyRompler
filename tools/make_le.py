# SPDX-License-Identifier: MIT
"""Makes a smaller copy of a sample library for TommyRompler LE: every sample as Ogg Vorbis, mono where it is mono.

    python tools/make_le.py <library folder> <LE folder> [--kits-q 6] [--voices-q 4] [--mono-below -40] [--jobs n] [--keep <folder name>]

The LE folder mirrors the library: each .flac or .wav becomes an .ogg beside where it was, each .sfz is copied with its sample= paths
pointing at them, other files are copied. Run it again after the library grows: only what is new or changed is made. Files in the LE
folder that the library no longer has are removed.

Mono: a sample whose side (L-R)/2 is more than --mono-below dB under its mid (L+R)/2 is made mono, as the mid (TommyRompler plays a
mono sample on both sides). Kits (a folder under genos-sett) get --kits-q: cymbals and hi-hats show lossy coding first (pre-echo).
--keep: what lies under a folder of this name is copied as it is, and so is an SFZ that plays from it (percussion, say).
Vorbis keeps the length to the sample (the file's last granule position), so loop points stay right; the tool checks it for every file.
"""
import argparse, concurrent.futures, os, re, shutil, subprocess, sys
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


def make(src, dst, quality, mono_below):
    """Returns (mono, frames) and writes dst."""
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=channels", "-of", "csv=p=0", str(src)],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    channels = int(probe.stdout.strip() or 1)
    x = np.frombuffer(frames(src), np.float32).reshape(-1, channels).astype(np.float64)
    mono = channels == 1
    if channels == 2:
        m, s = (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2
        mono = 10 * np.log10((s ** 2).mean() / max((m ** 2).mean(), 1e-20) + 1e-30) < mono_below
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_suffix(".tmp.ogg")
    ffmpeg("-i", str(src), *(["-af", "pan=mono|c0=0.5*c0+0.5*c1"] if mono and channels == 2 else []), "-c:a", "libvorbis", "-q:a", str(quality), str(tmp))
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
    o = a.parse_args()

    wanted, work = set(), []
    for f in sorted(o.library.rglob("*")):
        if not f.is_file():
            continue
        rel = f.relative_to(o.library)
        kept = any(k in rel.parts for k in o.keep)
        if f.suffix.lower() in AUDIO and not kept:
            dst = o.le / rel.with_suffix(".ogg")
            wanted.add(dst)
            if not dst.exists() or dst.stat().st_mtime < f.stat().st_mtime:
                kit = "genos-sett" in rel.parts
                work.append((f, dst, o.kits_q if kit else o.voices_q))
        else:
            dst = o.le / rel
            wanted.add(dst)
            if not dst.exists() or dst.stat().st_mtime < f.stat().st_mtime:
                dst.parent.mkdir(parents=True, exist_ok=True)
                plays_kept = f.suffix.lower() == ".sfz" and any(
                    re.search(rf"\b(default_path|sample)={re.escape(k)}[\\/]", f.read_text(encoding="utf-8")) for k in o.keep)
                if f.suffix.lower() == ".sfz" and not kept and not plays_kept:
                    dst.write_text(SAMPLE.sub(r"\1.ogg", f.read_text(encoding="utf-8")), encoding="utf-8")
                else:
                    shutil.copy2(f, dst)

    print(f"{len(work)} samples to make, {o.jobs} at a time", flush=True)
    done = monos = 0
    failed = []
    with concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
        futures = {pool.submit(make, src, dst, q, o.mono_below): src for src, dst, q in work}
        for fu in concurrent.futures.as_completed(futures):
            done += 1
            try:
                monos += fu.result()
            except Exception as e:
                failed.append(f"{futures[fu]}: {e}")
            if done % 500 == 0:
                print(f"  {done}/{len(work)}", flush=True)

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
