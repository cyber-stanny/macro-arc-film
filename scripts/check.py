#!/usr/bin/env python3
"""Verify a rendered movie against score.py and print evidence for visual review."""
import argparse
from fractions import Fraction
import json
from pathlib import Path
import subprocess as sp

import numpy as np


def sheet_options(path, score, width, height):
    cuts, write, flip = score["cuts"], score["write"], score["flip"]
    mids = [(a + b) // 2 for a, b in zip(cuts, cuts[1:] + [write])]
    # Bound sheet size even for a long score. Keep both sides of key changes.
    frames = {mids[i] for i in np.linspace(0, len(mids) - 1, min(40, len(mids)), dtype=int)}
    frames.update([max(0, score["first"] - 1), score["first"], write,
                   (write + flip) // 2, flip - 1, flip, score["frames"] - 1])
    select = "+".join(f"eq(n,{n})" for n in sorted(frames))
    cols = 5 if width >= height else 6
    rows = (len(frames) + cols - 1) // cols
    filters = [f"select='{select}'", "scale=320:-2" if width >= height else "scale=-2:320"]
    if b"drawtext" in sp.check_output(["ffmpeg", "-hide_banner", "-filters"]):
        filters.append(r"drawtext=text='%{pts\:hms}':fontsize=13:fontcolor=white:"
                       "box=1:boxcolor=black@0.65:x=4:y=4")
    filters.append(f"tile={cols}x{rows}:padding=3")
    path.parent.mkdir(parents=True, exist_ok=True)
    return ["-map", "0:V:0", "-vf", ",".join(filters), "-frames:v", "1",
            "-q:v", "2", "-update", "1", str(path)]


def decode(cmd, cues):
    # Count actual frames without frame-rate correction. Only keep cue pairs.
    wanted = set(cues) | {f - 1 for f in cues}
    count, frames = 0, {}
    with sp.Popen(cmd, stdout=sp.PIPE) as proc:
        while True:
            buf = proc.stdout.read(160 * 90 * 3)
            if not buf:
                break
            if count in wanted:
                frames[count] = np.frombuffer(buf, np.uint8).reshape(-1, 3).astype(float)
            count += 1
        if proc.wait():
            raise ValueError("FFmpeg decode or sheet generation failed")
    return count, frames


def report(score, frames, cues, offset):
    print("cue    frame   RGB MAE /255   picture minus nearest score onset (ms)")
    onsets, errors = score["onsets_ms"], []
    for f, label in sorted(cues.items()):
        ms = 1000 * (f / score["fps"] + offset)
        delta = ms - min(onsets, key=lambda t: abs(ms - t)) if onsets else None
        if label == "cut" and delta is not None:
            errors.append(abs(delta))
        diff = np.abs(frames[f] - frames[f - 1]).mean() if f else None
        change = f"{diff:.2f}" if f else "n/a"
        timing = f"{delta:+.1f}" if onsets else "n/a"
        weak = f and label != "write" and diff < 2
        print(f"{label:6} {f:5}   {change:>8}       {timing}" + ("  REVIEW: subtle change" if weak else ""))
    if errors:
        print(f"{len(errors)} cuts | absolute timing median {np.median(errors):.1f} ms, "
              f"max {max(errors):.1f} ms")
    before, after = (frames[score["flip"] + i] for i in (-1, 0))
    print(f"Flip mean RGB {before.mean():.1f} -> {after.mean():.1f}, "
          f"mean channel spread {np.ptp(before, axis=1).mean():.1f} -> "
          f"{np.ptp(after, axis=1).mean():.1f} (0 = grayscale)")
    if abs(after.mean() - before.mean()) < 60 or np.ptp(after, axis=1).mean() > 12:
        print("REVIEW: weak inversion or colored end card")


def check_cover(ff, covers, width, height, last):
    if len(covers) != 1:
        raise ValueError(f"Expected one attached cover, found {len(covers)}")
    c = covers[0]
    if (c["codec_name"], c["width"], c["height"]) != ("mjpeg", width, height):
        raise ValueError("Cover must be a JPEG at the movie resolution")
    buf = sp.check_output(ff+["-map",f"0:{c['index']}","-frames:v","1","-vf","scale=160:90",
                              "-pix_fmt","rgb24","-f","rawvideo","-"])
    thumb = np.frombuffer(buf, np.uint8).reshape(last.shape)
    error = np.abs(thumb-last).mean()
    if error > 3:
        raise ValueError(f"Cover differs from closing title (RGB MAE {error:.2f}/255)")
    print(f"JPEG cover {width}x{height} | last frame RGB MAE {error:.2f}/255")


def check(args):
    s = json.loads(args.score.read_text(encoding="utf-8"))
    fps, n = s["fps"], s["frames"]
    streams = json.loads(sp.check_output(["ffprobe", "-v", "error", "-show_streams",
                                         "-of", "json", str(args.movie)]))["streams"]
    covers = [x for x in streams if x.get("disposition",{}).get("attached_pic")]
    v, a = (next((x for x in streams if x["codec_type"] == k and x not in covers), None)
            for k in ("video", "audio"))
    if not v or not a:
        raise ValueError("Expected video and audio streams")
    width, height = v["width"], v["height"]
    vs, aus = float(v["start_time"]), float(a["start_time"])
    vd, ad = float(v["duration"]), float(a["duration"])
    print(f"{width}x{height} {v['avg_frame_rate']} fps | video/audio start {vs:.6f}/{aus:.6f}s "
          f"| duration {vd:.6f}/{ad:.6f}s")
    if f"{width}x{height}" != args.size or abs(float(Fraction(v["avg_frame_rate"])) - fps) > .01:
        raise ValueError(f"Expected {args.size} at {fps} fps")
    if max(abs(vs), abs(aus), abs(vs - aus)) > .001:
        raise ValueError("Expected both streams to start at zero")
    if abs(vd - n / fps) > .5 / fps or abs(ad - s["duration"]) > max(1 / fps, .025):
        raise ValueError(f"Expected video/audio duration {n/fps:.6f}/{s['duration']:.6f}s")
    cues = {f: "cut" for f in s["cuts"][1:]}
    cues.update({s[k]: k for k in ("first", "write", "flip")})
    ff = ["ffmpeg", "-v", "error", "-nostdin", "-xerror", "-i", str(args.movie)]
    cmd = ff + ["-map", "0:V:0", "-vf", "scale=160:90", "-pix_fmt", "rgb24",
                "-fps_mode", "passthrough", "-f", "rawvideo", "-", "-map", "0:a:0", "-f", "null", "-"]
    if args.sheet:
        if args.sheet.suffix.lower() not in (".jpg", ".jpeg", ".png") or args.sheet.resolve() in (
                args.score.resolve(), args.movie.resolve(), Path(s["music"]).resolve()):
            raise ValueError("Choose a separate JPG or PNG sheet path")
        cmd += ["-y", *sheet_options(args.sheet, s, width, height)]
    count, frames = decode(cmd, set(cues) | {n-1})
    if count != n:
        raise ValueError(f"Decoded {count} frames, expected {n}")
    check_cover(ff, covers, width, height, frames[n-1])
    digest = sp.check_output(ff + ["-map", "0:a:0", "-c:a", "copy", "-f", "hash",
                                   "-hash", "sha256", "-"]).decode().strip().split("=")[-1]
    print(f"Decoded {count} frames and audio | audio SHA-256 {digest}")
    if digest != s["sha256"]:
        if args.require_copy:
            raise ValueError("Expected identical audio packets")
        print("REVIEW: audio differs, check re-encoding or music choice before judging sync")
    else:
        print("Audio packets match score")
    report(s, frames, cues, vs - aus)
    if args.sheet:
        print(f"Sheet: {args.sheet.resolve()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("score", type=Path)
    parser.add_argument("movie", type=Path)
    parser.add_argument("--size", default="1920x1080", help="Expected WIDTHxHEIGHT")
    parser.add_argument("--sheet", type=Path, help="Write a review JPG or PNG")
    parser.add_argument("--require-copy", action="store_true", help="Fail on audio packet hash mismatch")
    try:
        check(parser.parse_args())
    except (OSError, KeyError, ValueError, ZeroDivisionError, sp.CalledProcessError) as exc:
        parser.error(str(exc))
