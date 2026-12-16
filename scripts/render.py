#!/usr/bin/env python3
"""Render a music-spotted 16:9 short from a local story, with no network access."""
import argparse
import ctypes as ct
import json
import math
import os
from pathlib import Path
import shutil
import subprocess as sp
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import gaussian_filter
import score

HERE = Path(__file__).resolve().parent
FF = ["ffmpeg", "-v", "error", "-xerror", "-nostdin"]
STILL = {".jpg", ".jpeg", ".webp", ".bmp", ".tif", ".tiff", ".png", ".avif"}
EFFECTS = {"none", "dawn", "glint", "neon", "spray", "mist", "pour", "rain", "embers", "harbor", "fireworks"}


def ease(t):
    t = min(max(t, 0.), 1.)
    return t*t*(3-2*t)


def compile_fx(tmp):
    lib = tmp / "optics.so"
    sp.run([os.environ.get("CXX", "c++"), "-O3", "-std=c++17", "-fPIC", "-shared",
            "-ffast-math", str(HERE / "optics.cpp"), "-o", str(lib)], check=True)
    fx = ct.CDLL(str(lib))
    p, i, d, f = ct.c_void_p, ct.c_int, ct.c_double, ct.c_float
    fx.animate.argtypes = [p, i, i, ct.c_char_p, i, i] + [d]*7
    fx.caption.argtypes = [p, i, i, p, p, i, i, i, f, i, i]
    fx.title.argtypes = [p, i, i, p, i, i, i, f, f, i, f]
    fx.animate.restype = fx.caption.restype = fx.title.restype = None
    return fx


def font(base, script, spec, size):
    tc = spec.get("traditional", False)
    if script in spec:
        return ImageFont.truetype(str(base / spec[script]), size, index=spec.get(script+"_index", 0))
    if script == "zh":
        sources = [("/System/Library/Fonts/Supplemental/Songti.ttc", 2 if tc else 1),
                   ("/usr/share/fonts/opentype/noto/NotoSerifCJK-Bold.ttc", 3 if tc else 2),
                   ("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", 3 if tc else 2)]
    else:
        sources = [("/System/Library/Fonts/Avenir Next.ttc", 5),
                   ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 0)]
    for path, index in sources:
        if Path(path).is_file():
            return ImageFont.truetype(path, size, index=index)
    raise ValueError(f"Specify fonts.{script} in story.json (path to a usable font).")


def lettering(base, fonts, width, zh, en, mode="place"):
    # Rasterize only type. Footage passes directly from FFmpeg to the FX library.
    mark, end = mode == "mark", mode == "end"
    k = width/1920
    spec = [(zh, "zh", 750 if mark else 56 if end else 62, 0 if mark else 14 if end else 13)]
    if en and not mark:
        spec.append((en.upper(), "en", 29 if len(en)>23 else 31,
                     3.2 if len(en)>23 else 6 if len(en)<=13 else 4.6))
    lines = []
    for text, lang, size, space in spec:
        if not text or "\n" in text:
            raise ValueError("Use short, single-line text.")
        for z in range(2):
            face = font(base, lang, fonts, max(1,round(size*k)))
            step = [face.getlength(c) + space*k for c in text]
            span = sum(step) - space*k
            if mark or span <= .86*width:
                break
            size *= .85*width/span
            space *= .85*width/span
        lines.append((text,face,step,span))
    mw = math.ceil(max(s[3] for s in lines) + (170 if mark else 410)*k)
    mh = round((1000 if mark else 362)*k)
    canvas = Image.new("L", (mw,mh))
    draw = ImageDraw.Draw(canvas)
    for row,(text,face,steps,span) in enumerate(lines):
        x = (mw-span)/2
        y = mh/2 + ((row-.5)*64*k if len(lines)==2 else 0)
        _,lo,_,hi = face.getbbox(text)
        for c,delta in zip(text,steps):
            draw.text((round(x),round(y-(lo+hi)/2)),c,font=face,fill=255)
            x += delta
    alpha = np.asarray(canvas)
    if mark:
        return alpha
    blur = gaussian_filter(alpha, max(.4, 3*k))
    return alpha, blur


def logotype(base, story):
    if not story.get("ink"):
        return lettering(base, story.get("fonts",{}), 1920, story["title"], "", "mark")
    vf = ("scale=2400:1200:force_original_aspect_ratio=decrease:flags=lanczos,"
          "pad=2400:1200:(ow-iw)/2:(oh-ih)/2:white,format=gray,negate,"
          "lut=y='clip((val-8)*1.065,0,255)'")
    data = sp.check_output(FF+["-i", str(base/story["ink"]), "-vf", vf, "-frames:v", "1",
                               "-pix_fmt","gray","-f","rawvideo","-"])
    ink = np.frombuffer(data, np.uint8).reshape(1200,2400)
    if not .003 < (ink>75).mean() < .65:
        raise ValueError("ink must be an isolated black wordmark on white.")
    return ink


def frames(src, shot, w, h, fps, count):
    still = shot.get("still", src.suffix.lower() in STILL)
    args = FF.copy()
    if not still:
        args += ["-ss", str(shot.get("start",0))]
    args += ["-i", str(src), "-map", "0:v:0"]
    filters = []
    if not still:
        speed = float(shot.get("speed",1))
        if speed <= 0:
            raise ValueError("speed must be positive")
        filters += [f"setpts=(PTS-STARTPTS)/{speed}",f"fps={fps}"]
    if "crop" in shot:
        x,y,cw,ch = map(int,shot["crop"])
        filters.append(f"crop={cw}:{ch}:{x}:{y}")
    elif "tile" in shot:
        tile = shot["tile"]
        if tile not in ("tl","tr","bl","br","top","bottom"):
            raise ValueError(f"Bad tile {tile}")
        cw = "iw/2" if len(tile)==2 else "iw"
        x = "iw/2" if tile in ("tr","br") else "0"
        y = "ih/2" if tile.startswith("b") else "0"
        filters.append(f"crop={cw}-12:ih/2-12:{x}+6:{y}+6")
    if shot.get("grade") == "amber":
        filters += ["eq=contrast=1.16:saturation=1.21:brightness=-0.071",
                    "colorbalance=rs=-0.073:gs=0.046:bm=-0.045:rh=0.16:gh=0.04:bh=-0.166",
                    "curves=b='0/0.062 0.43/0.475 1/0.816':g='0/0.024 0.38/0.419 1/0.94'"]
    filters += [f"scale={w}:{h}:force_original_aspect_ratio=increase:flags=lanczos",
                f"crop={w}:{h}", "setsar=1"]
    args += ["-vf", ",".join(filters), "-frames:v",str(1 if still else count),
             "-pix_fmt","rgb24","-f","rawvideo","-"]
    with sp.Popen(args,stdout=sp.PIPE) as p:
        try:
            for j in range(count):
                if j == 0 or not still:
                    buf = p.stdout.read(w*h*3)
                    if len(buf) != w*h*3:
                        raise ValueError(f"Short or unreadable shot {src} at frame {j}/{count}")
                yield np.frombuffer(buf, np.uint8).copy()
            if p.wait():
                raise ValueError(f"Decoder failed on {src}")
        finally:
            if p.poll() is None:
                p.terminate()


def render(project, output, w, tmp):
    base = project.parent
    story = json.loads(project.read_text(encoding="utf-8"))
    plan = json.loads((base/story.get("score","score.json")).read_text(encoding="utf-8"))
    music = base/plan["music"]
    meta = score.info(music)
    digest = score.audio(music,"-c:a","copy","-f","hash","-hash","sha256","-").decode().strip().split("=")[-1]
    if digest != plan["sha256"]:
        raise ValueError("Music changed. Regenerate the score and conform shots first.")
    h, fps, total = w*9//16, plan["fps"], plan["frames"]
    cuts, first, write, flip = (plan[k] for k in ("cuts","first","write","flip"))
    if not (cuts and cuts[0]==0 and cuts==sorted(set(cuts)) and cuts[-1]<write<flip<total):
        raise ValueError("Invalid timeline. Cuts must increase from zero, before write, flip and end.")
    if len(story["shots"]) != len(cuts):
        raise ValueError(f"Need one shot per cut ({len(cuts)}), got {len(story['shots'])}.")
    if not story["title"].strip():
        raise ValueError("Missing title")
    for s in story["shots"]:
        if not (base/s["src"]).is_file():
            raise FileNotFoundError(base/s["src"])
        for param in ("x","apex","water","power","bend"):
            if param in s:
                bounds = (-1,1) if param=="bend" else (0,2 if param=="power" else 1)
                if not bounds[0] <= s[param] <= bounds[1]:
                    raise ValueError(f"{param} out of range {bounds}")
        if s.get("fx","none") not in EFFECTS:
            raise ValueError(f"Unknown effect {s['fx']}")
    fonts = story.get("fonts",{})
    labels = []
    for l in story.get("labels",[]):
        a,b = l["start"], l["stop"]
        if not 0 <= a < b <= len(cuts):
            raise ValueError(f"Invalid label span {l}")
        start = max(first,cuts[a]) if not a else cuts[a]
        stop = (cuts+[write])[b] - round(l.get("early_out",0)*fps)
        if not start < stop <= (cuts+[write])[b]:
            raise ValueError("early_out must leave a nonempty label")
        if labels and labels[-1][1] > start:
            raise ValueError("Overlapping labels")
        labels.append((start,stop,l,lettering(base,fonts,w,l["zh"],l["en"])))
    ink = logotype(base,story)
    endtext = lettering(base,fonts,w,story["tagline"],story.get("english",""),"end")
    fx = compile_fx(tmp)
    reveal = flip-write
    hard_title = plan.get("preset") == score.FOOD_PRESET
    live = write if hard_title else write+round(.64*reveal)
    audio = ["copy"] if meta["codec_name"]=="aac" else ["aac","-b:a","224k"]
    args = FF+["-f","rawvideo","-pix_fmt","rgb24","-s:v",f"{w}x{h}","-framerate",str(fps),
               "-i","pipe:0","-i",str(music),"-map","0:v","-map","1:a:0",
               "-vf","scale=in_range=full:out_range=tv:out_color_matrix=bt709,format=yuv420p",
               "-c:v","libx264","-preset","fast","-crf","15","-colorspace","bt709",
               "-color_primaries","bt709","-color_trc","bt709","-c:a",*audio,
               "-map_metadata","-1","-map_chapters","-1","-movflags","+faststart",str(output)]
    def print_text(rgb, pair, y, alpha, dark=False, end=False):
        mask, shade = pair
        fx.caption(rgb.ctypes.data,w,h,mask.ctypes.data,shade.ctypes.data,
                   mask.shape[1],mask.shape[0],round(y),alpha,int(dark),int(end))
    cues = set(plan["accents"]) | {first}
    last = -fps
    with sp.Popen(args, stdin=sp.PIPE) as p:
        for idx,(a,b,s) in enumerate(zip(cuts,cuts[1:]+[live],story["shots"])):
            effect = s.get("fx","none")
            bend = s.get("bend",.18 if effect in ("glint","spray","neon","embers") else 0)
            print(f"{idx+1}/{len(cuts)}  f{a}…{b-1}  {s['src']}  {effect}",flush=True)
            for j,rgb in enumerate(frames(base/s["src"],s,w,h,fps,b-a)):
                f = a+j
                if f in cues:
                    last = f
                hit = math.exp(-15*(f-last)/fps)
                fx.animate(rgb.ctypes.data,w,h,effect.encode(),j,b-a,fps,s.get("apex",.32),
                           s.get("x",.5),s.get("power",1),s.get("water",.70),bend,hit)
                if f < first:
                    np.multiply(rgb,.37,out=rgb,casting="unsafe")
                for start,stop,l,pair in labels:
                    if start <= f < stop:
                        t = (f-start)/fps
                        alpha = ease((t+.02)/.113)*ease(((stop-f)/fps-.012)/.142)
                        if start==first:
                            alpha = (.72+.28*ease(t/.11))*ease((stop-f)/(.18*fps))
                        y = h*l.get("y",.118)+(32+7*(1-ease(t/.31)))*w/1920
                        print_text(rgb,pair,y,alpha,s.get("dark",l.get("dark",False)))
                if f >= write:
                    fx.title(rgb.ctypes.data,w,h,ink.ctypes.data,*ink.shape[::-1],len(story["title"]),
                             (f-write)/(.78*reveal),ease((f-write)/max(1,live-write)),0,.438)
                p.stdin.write(rgb)
        for f in range(live,total):
            rgb = np.empty(w*h*3,np.uint8)
            fx.title(rgb.ctypes.data,w,h,ink.ctypes.data,*ink.shape[::-1],len(story["title"]),
                     1. if hard_title else min(1,(f-write)/(.78*reveal)),1,int(f>=flip),.438)
            if hard_title:
                print_text(rgb,endtext,h*.886,1.,f>=flip,True)
            elif f >= flip:
                alpha = ease((f-flip+1)/min(.32*fps,(total-flip)*.48))
                print_text(rgb,endtext,h*(.886+.01*(1-alpha)),alpha,True,True)
            p.stdin.write(rgb)
        p.stdin.close()
        if p.wait():
            raise RuntimeError("Encoding failed")
    return total


def attach_cover(movie, output, total):
    """Embed the final, fully revealed title without inserting a frame."""
    cover = output.with_suffix(".jpg")
    sp.run(FF+["-i",str(movie),"-map","0:V:0","-vf",f"select=eq(n\\,{total-1})",
               "-frames:v","1","-pix_fmt","yuvj444p","-q:v","1","-update","1",
               str(cover)],check=True)
    sp.run(FF+["-i",str(movie),"-i",str(cover),"-map","0:V:0","-map","0:a:0",
               "-map","1:v:0","-map_metadata","0","-c","copy","-disposition:v:1",
               "attached_pic","-movflags","+faststart",str(output)],check=True)
    embedded = sp.check_output(FF+["-i",str(output),"-map","0:v:1","-c","copy",
                                   "-f","image2pipe","-"])
    if not embedded or embedded != cover.read_bytes():
        raise ValueError("Embedded cover does not match the title frame")
    print(f"Cover: frame {total-1} (JPEG, attached_pic)")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("project",type=Path)
    ap.add_argument("--out",type=Path,required=True)
    ap.add_argument("--width",type=int,default=1920)
    args = ap.parse_args()
    dst = args.out.expanduser().absolute()
    if dst.exists() or dst.suffix.lower() != ".mp4":
        ap.error("Choose a new .mp4 output path.")
    if args.width%32 or args.width<320:
        ap.error("--width should be a multiple of 32, at least 320.")
    for tool in ("ffmpeg","ffprobe",os.environ.get("CXX","c++")):
        if not shutil.which(tool):
            ap.error("Missing "+tool)
    try:
        dst.parent.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=dst.parent) as work:
            movie = Path(work)/"movie.mp4"
            total = render(args.project.expanduser().resolve(),movie,args.width,Path(work))
            final = Path(work)/"with-cover.mp4"
            attach_cover(movie,final,total)
            os.link(final,dst)
        print(dst)
    except (ValueError, KeyError, OSError, RuntimeError, sp.CalledProcessError) as exc:
        ap.error(str(exc))


if __name__ == "__main__":
    main()
