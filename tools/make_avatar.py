#!/usr/bin/env python3
# MuseNX2 — SPDX-License-Identifier: MIT
"""Makes a character for MuseNX2 out of your own files, as a ZIP for /switch/MuseNX2/import:

  python3 tools/make_avatar.py --name "My friend" --author me --license "CC BY 4.0" \\
      idle=idle.mp4 listening=listen.gif speaking=talk_%03d.png@12 --matte "#00ff00"

Each NAME=FILE is an animation: idle, listening, thinking, speaking, sleeping, connecting, happy, surprised, sad, wave.
FILE is whatever ffmpeg reads; FILE@FPS gives the speed of loose pictures. What has transparency (PNG, GIF, WebP, ProRes,
VP9 with alpha) keeps it. --matte says how to take out a plain background: white, black, #rrggbb or none.
Use only what is yours, or what its license lets you use. The tool asks who made it, and it goes with the character."""
import argparse, json, pathlib, re, subprocess, sys, tempfile, zipfile
NAMES = ("idle", "listening", "thinking", "speaking", "sleeping", "connecting", "happy", "surprised", "sad", "wave")
def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("animations", nargs="+"); p.add_argument("--name", required=True); p.add_argument("--author", required=True); p.add_argument("--license", required=True)
    p.add_argument("--matte", default="none"); p.add_argument("--height", type=int, default=640); p.add_argument("--scale", type=float, default=1.0); p.add_argument("--accent", default="#40D6C6"); p.add_argument("--out")
    a = p.parse_args(); once = {"happy", "surprised", "sad", "wave"}
    if not re.fullmatch(r"none|white|black|#[0-9a-fA-F]{6}", a.matte): p.error("--matte: none, white, black or #rrggbb")
    slug = re.sub(r"[^A-Za-z0-9_-]+", "-", a.name).strip("-").lower() or "avatar"; out = pathlib.Path(a.out or f"{slug}.zip"); made = {}
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        for one in a.animations:
            name, _, src = one.partition("="); src, _, fps = src.partition("@")
            if name not in NAMES or not src: p.error(f"{one}: NAME=FILE, with NAME one of {', '.join(NAMES)}")
            rate = ["-framerate", fps] if fps else []
            pix = subprocess.run(["ffprobe", "-v", "error", *rate, "-select_streams", "v:0", "-show_entries", "stream=pix_fmt", "-of", "csv=p=0", src], capture_output=True, text=True).stdout.strip()
            if not pix: sys.exit(f"{src}: ffmpeg does not read it")
            alpha = a.matte == "none" and (re.search(r"a(64|128)?(le|be)?$|^(rgba|argb|bgra|abgr|pal8|ya8|yuva)", pix) is not None)
            size = f"scale=-2:'min({a.height},ih)':flags=lanczos,format=rgba"
            # H.264 has no transparency: it goes at the right, as a second picture.
            graph = f"[0:v]{size},split[c][m];[c]premultiply=inplace=1,format=yuv420p[c1];[m]alphaextract,format=yuv420p[m1];[c1][m1]hstack,crop=trunc(iw/4)*4:trunc(ih/2)*2" if alpha else f"[0:v]{size},format=yuv420p,crop=trunc(iw/2)*2:trunc(ih/2)*2"
            if alpha: graph = graph.replace("premultiply=inplace=1,", "")
            r = subprocess.run(["ffmpeg", "-v", "error", "-y", *rate, "-i", src, "-filter_complex", graph, "-an", "-c:v", "libx264", "-preset", "slow", "-crf", "18", "-bf", "0", "-g", "30", "-movflags", "+faststart", "-map_metadata", "-1", str(tmp / f"{name}.mp4")], capture_output=True, text=True)
            if r.returncode: sys.exit(f"{src}: {r.stderr.strip()[-400:]}")
            made[name] = {"video": f"{name}.mp4", "matte": "beside" if alpha else a.matte, "loop": name not in once}
        if "idle" not in made: p.error("idle is needed")
        first = next(x for x in a.animations if x.startswith("idle=")).split("=", 1)[1].partition("@")[0]
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", first, "-frames:v", "1", "-vf", "scale=-2:320:flags=lanczos,format=rgba", str(tmp / "preview.png")], check=True)
        (tmp / "avatar.json").write_text(json.dumps({"format": 1, "name": a.name, "author": a.author, "license": a.license, "accent": a.accent, "scale": a.scale, "preview": "preview.png", "animations": made}, ensure_ascii=False, indent=1))
        with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
            for f in sorted(tmp.iterdir()): z.write(f, f"{slug}/{f.name}")
    print(f"{out}: {', '.join(made)}, {out.stat().st_size / 1e6:.1f} MB. Copy it to /switch/MuseNX2/import and choose Bring in.")
main()
