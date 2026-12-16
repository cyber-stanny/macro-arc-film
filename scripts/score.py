#!/usr/bin/env python3
"""Spot picture changes and secondary action cues on a local soundtrack."""
import argparse
import json
import os
from pathlib import Path
import subprocess as sp
import tempfile

import numpy as np
from scipy import ndimage, signal

DEFAULT = Path.home() / ".local/share/macro-arc-film/default.m4a"
FOOD = DEFAULT.with_name("food.m4a")
TRACKS = {"default": DEFAULT, "food": FOOD}
# This fingerprint identifies the elementary stream across remuxes. No audio
# is distributed here. The approved opening includes two deliberate early cuts.
REFERENCE = "d992b22715d234a9da9d48809f084ff123d59b8624512e2f195b583d44545c3d"
CUTS_30 = [0, 38, 55, 70, 88, 101, 118, 124, 132, 148, 156, 164, 172, 184,
           196, 212, 220, 236, 260, 271, 286, 320, 335, 350, 367, 378, 400,
           413, 423, 434, 446, 459, 468]
# Selected attacks in ms, separately measured from the edit. Use the intervening
# notes for e.g. a light hitting the crest or a moving subject clearing frame.
ATTACKS = [107, 1284, 1818, 2343, 2926, 3380, 3944, 4125, 4400, 4933, 5198,
           5477, 5738, 6134, 6544, 6982, 7072, 7344, 7610, 7874, 8262, 8654,
           8858, 9046, 9258, 9525, 9678, 9930, 10296, 10466, 10678, 10900,
           11164, 11400, 11650, 11855, 12238, 12430, 12596, 12815, 13030,
           13225, 13330, 13545, 13655, 13768, 13942, 14108, 14295, 14460,
           14675, 14765, 14865, 14975, 15108, 15308, 15460, 15582, 15752,
           15888, 16024, 16696, 16902, 17032, 17202, 17368, 17826, 18236,
           18524, 18856, 19292]
# The 110 BPM edit ends with eleven short inserts over two beats. Their
# subdivisions are visual cuts, not extra musical attacks.
FOOD_PRESET = "rizhao-flavours-110"
FOOD_REFERENCE = "cc5fbb405ceb98b0a2354591754832284b6fe72c54252a38960b314320529a48"
FOOD_CUTS_60 = [0, 67, 132, 198, 214, 231, 263, 296, 312, 329, 362, 394,
                427, 460, 476, 493, 525, 558, 591, 624, 656, 689, 723, 755,
                787, 820, 854, 918, 924, 929, 935, 940, 946, 951, 957, 962,
                967, 975]
FOOD_ATTACKS = [18, 576, 838, 1116, 1386, 1668, 1932, 2200, 2478, 2758, 3022,
                3296, 3568, 3850, 4384, 4940, 5200, 5480, 5750, 6032, 6566,
                6842, 7120, 7386, 7660, 7930, 8214, 8748, 9302, 9570, 9856,
                10396, 10930, 11484, 11750, 12048, 12294, 12576, 13114, 13666,
                13934, 14229, 14760, 15294, 15850, 16114, 16662, 16940]
RATE = 24000


def audio(path, *args):
    return sp.check_output(["ffmpeg", "-nostdin", "-v", "error", "-xerror",
                            "-i", str(path), "-map", "0:a:0", *args])


def info(path):
    if not path.is_file():
        if path == FOOD:
            raise ValueError("Missing food soundtrack. Install it locally with --set-food FILE.")
        raise ValueError(f"Missing local music: {path}. Use --music FILE or --set-default FILE.")
    data = json.loads(sp.check_output([
        "ffprobe", "-v", "error", "-select_streams", "a:0",
        "-show_entries", "stream=codec_name,duration", "-of", "json", str(path)]))
    if not data["streams"]:
        raise ValueError(f"No audio stream: {path}")
    return data["streams"][0]


def install(path, destination):
    """Install one explicitly selected local track outside the skill."""
    codec = info(path)["codec_name"]
    destination.parent.mkdir(parents=True, exist_ok=True)
    if path.resolve() == destination.resolve():
        return
    # AAC/ALAC can be remuxed. Store the decoded sound of other codecs as ALAC.
    with tempfile.TemporaryDirectory(dir=destination.parent) as directory:
        temp = Path(directory) / "track.m4a"
        audio(path, "-map_metadata", "-1", "-map_chapters", "-1",
              "-c:a", "copy" if codec in ("aac", "alac") else "alac", str(temp))
        # Validate before replacing the selected track.
        analyze(temp, 30)
        temp.chmod(0o600)
        temp.replace(destination)


def detect(samples):
    """Positive spectral change in 2 ms steps, centered on each attack."""
    # Bound STFT workspace. Pad with silence only at the ends of the track.
    block, pad = 8 * RATE, 960
    padded = np.pad(samples, pad)
    parts = []
    for offset in range(0, len(samples), block):
        data = padded[offset:offset + block + 2 * pad]
        freq, _, z = signal.stft(data, RATE, nperseg=960, noverlap=912)
        mag = np.abs(z) ** .65
        rise = np.maximum(mag[:, 6:] - mag[:, :-6], 0)
        weight = np.where(freq < 225, 1.4, np.where(freq > 8000, .4, 1.0))
        weight[freq < 25] = 0
        flux = np.pad((rise * weight[:, None]).sum(axis=0), 3)
        parts.append(flux[pad // 48:pad // 48 + block // 48])
    flux = ndimage.gaussian_filter1d(np.concatenate(parts), 1.15)
    # Compare to the local bed as well as local peaks. This avoids converting
    # every high-frequency jitter into a cut, even across large dynamic changes.
    bed = ndimage.uniform_filter1d(flux, 201)
    envelope = ndimage.maximum_filter1d(flux, 601)
    floor = .05 * flux.max()
    level = np.maximum(floor, bed + .23 * (envelope - bed))
    peaks, props = signal.find_peaks(np.r_[0., flux, 0.], distance=61,
                                    prominence=max(1e-10, .036 * flux.max()))
    events = []
    for i, prominence in zip(peaks - 1, props["prominences"]):
        if flux[i] < level[i] or prominence < .13 * envelope[i]:
            continue
        if i * 48 >= len(samples) - 480:
            continue
        strength = (.75 * flux[i] + .25 * prominence) / (.56 * envelope[i] + .44 * flux.max())
        events.append((int(i * 2), float(strength)))
    return events


def compose(events, frames, fps):
    """Keep a sustained final shot, a brush reveal and one inversion."""
    hits = [(round(ms * fps / 1000), w) for ms, w in events]
    first = hits[0][0] if hits else 0

    def anchor(end, wanted, earliest, latest):
        # Prefer a real musical accent. In a fade or rest do not invent a beat.
        span = max(1, round(wanted))
        options = [(w - .35 * abs(end - f - span) / span, f)
                   for f, w in hits if earliest <= f <= latest]
        return max(options)[1] if options else max(earliest, min(latest, end - span))

    hold = min(.15 * frames, 2.35 * fps)
    flip = anchor(frames, hold, max(2, round(frames - 1.5 * hold)),
                  min(frames - 1, round(frames - .6 * hold)))
    reveal = min(.125 * frames, .83 * fps)
    write = anchor(flip, reveal, max(1, round(flip - 1.37 * reveal)),
                   min(flip - 1, round(flip - .69 * reveal)))

    # Competing attacks near a cut stay available to the motion designer.
    # The interval adapts to local phrasing. A quiet passage may stay uncut.
    cuts = [0]
    positions = np.array([f for f, _ in hits])
    for frame, weight in sorted(hits, key=lambda v: -v[1]):
        if frame <= first or frame >= write - .48 * fps or weight < .19:
            continue
        local = positions[np.abs(positions - frame) <= fps]
        spacing = np.median(np.diff(local)) if len(local) > 1 else fps
        gap = max(1, round(np.clip(spacing * 1.35, .22 * fps, .41 * fps)))
        if all(abs(frame - other) >= gap for other in cuts):
            cuts.append(frame)
    return sorted(cuts), first if first < write else 0, write, flip


def analyze(path, fps):
    path = path.expanduser().resolve()
    meta = info(path)
    fingerprint = audio(path, "-c:a", "copy", "-f", "hash", "-hash", "sha256",
                        "-").decode().strip().split("=")[-1]
    samples = np.frombuffer(audio(path, "-ac", "1", "-ar", str(RATE),
                                  "-f", "f32le", "-"), dtype="<f4")
    # Honor explicit AAC end trims but exclude padding reported by e.g. MP3.
    duration = len(samples) / RATE
    declared = float(meta.get("duration", duration))
    if 0 < duration - declared < .05:
        duration = declared
        samples = samples[:round(duration * RATE)]
    frames = round(duration * fps)
    if frames < 3 or not np.max(np.abs(samples)) > 1e-7:
        raise ValueError("The selected track is silent or too short for this timeline.")
    if fingerprint == REFERENCE and abs(duration - 20.05333) < .002:
        preset = "arc-20"
        onsets = ATTACKS
        cuts = sorted({round(f * fps / 30) for f in CUTS_30})
        first, write, flip = (round(f * fps / 30) for f in [3, 494, 521])
    elif fingerprint == FOOD_REFERENCE and abs(duration - 17.6) < .002:
        preset = FOOD_PRESET
        onsets = FOOD_ATTACKS
        first, write, flip = 0, round(983 * fps / 60), round(1016 * fps / 60)
        cuts = sorted({round(f * fps / 60) for f in FOOD_CUTS_60} - {write})
    else:
        preset = "detected"
        events = detect(samples)
        cuts, first, write, flip = compose(events, frames, fps)
        onsets = [ms for ms, _ in events]
    # Align double-rounded reference accents with the approved cut instead of
    # accidentally prompting a second flash one frame before or after it.
    accents = {round(ms * fps / 1000) for ms in onsets}
    if preset == "arc-20":
        for frame in cuts[1:]:
            accents.difference_update((frame - 1, frame + 1))
            accents.add(frame)
    elif preset == FOOD_PRESET:
        accents.update((first, write))
    accents = sorted(f for f in accents if 0 <= f < frames)
    return dict(music=str(path), fps=fps, frames=frames, cuts=cuts, first=first,
                accents=accents, write=write, flip=flip, onsets_ms=onsets,
                preset=preset, duration=duration, sha256=fingerprint)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    src = parser.add_mutually_exclusive_group()
    src.add_argument("--music", type=Path, help="Audio or video for this project only")
    src.add_argument("--track", choices=TRACKS, help="Use a saved track for this project only")
    src.add_argument("--set-default", type=Path, help="Install a personal music bed")
    src.add_argument("--set-food", type=Path, help="Save an optional food soundtrack, keeping the default")
    parser.add_argument("--fps", type=int, help="Frames per second (food: 60, otherwise: 30)")
    parser.add_argument("--out", type=Path, help="Project score JSON")
    args = parser.parse_args()
    source = args.set_food or args.set_default
    track = args.track
    if source:
        track = "food" if args.set_food else "default"
    if args.fps is None:
        args.fps = 60 if track == "food" else 30
    if args.fps <= 0 or not (args.out or source):
        parser.error("Use a positive --fps and supply --out, --set-default or --set-food.")
    try:
        if track:
            path = TRACKS[track]
        else:
            path = args.music or Path(os.environ.get("MACRO_ARC_MUSIC") or DEFAULT)
        if args.out:
            dst = args.out.expanduser().resolve()
            if dst in {p.expanduser().resolve() for p in (path, DEFAULT, FOOD, source) if p}:
                parser.error("Do not overwrite the soundtrack.")
        if source:
            install(source.expanduser().resolve(), path)
            print(f"Installed {path}")
        if args.out:
            score = analyze(path, args.fps)
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_text(json.dumps(score, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            print(f"{score['preset']} · {score['frames']} frames · {len(score['cuts'])} shots · {dst}")
    except (OSError, ValueError, sp.CalledProcessError) as e:
        parser.error(str(e))


if __name__ == "__main__":
    main()
