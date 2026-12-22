"""The walkthrough: a short video for each feature, a video for each chapter, the whole tour and the release video,
from one folder of feature files (tools/video/walkthrough/).

    python -I tools/video/walkthrough.py list   [--chapter 07] [--todo]
    python -I tools/video/walkthrough.py probe  <id> [<n>]        (steps 1..n, then a still: <out>/probe/<id>-<n>.png)
    python -I tools/video/walkthrough.py record <id>... | --todo | --chapter NN
    python -I tools/video/walkthrough.py setup  <name>            (a setup run: unrecorded steps that make a demo file)
    python -I tools/video/walkthrough.py feature <id>...          (<out>/features/<id>.mp4: the feature's card and clip)
    python -I tools/video/walkthrough.py chapter <NN>...          (<out>/chapters/NN.mp4)
    python -I tools/video/walkthrough.py tour                     (<out>/walkthrough.mp4: every chapter)
    python -I tools/video/walkthrough.py release                  (<out>/whats-new.mp4: the features tagged new)

walkthrough/chapters.json lists the chapters, each with its features in order. A feature is walkthrough/<id>.json:

    {"name": "Units", "card": "One line for the feature's card", "tags": ["new"],
     "map": "$DEMO/maps/Crossroads.pud" | "$DEMO/Projects/Iron Legion/Iron Legion.w2proj" | null,
     "settings": {...}, "picks": ["$DEMO/media/cover.png"], "steps": [...demo_video.py's steps...]}

The demo files are kept in walkthrough/assets.json's folder (PUDFORGE_DEMO_ASSETS, default .handoff/video/assets):
before each run that folder is copied over the demo folder ($DEMO, C:/PUDForgeDemo), so every recording starts from
the same files and nothing it shows is under the user's own folder. The settings every run gets are BASE_SETTINGS.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WT = os.path.join(HERE, "walkthrough")
DEMO = os.environ.get("PUDFORGE_DEMO", "C:/PUDForgeDemo")
ASSETS = os.environ.get("PUDFORGE_DEMO_ASSETS", os.path.join(ROOT, ".handoff", "video", "assets"))
OUT = os.environ.get("PUDFORGE_VIDEO_OUT", os.path.join(ROOT, ".handoff", "video", "walkthrough"))
EXE = os.environ.get("PUDFORGE_EXE", os.path.join(ROOT, "build-app", "Release", "PUDForge.exe"))
GAME = os.environ.get("PUDFORGE_DEMO_GAME", "C:/Program Files (x86)/Warcraft II Remastered")
VERSION = os.environ.get("PUDFORGE_VIDEO_VERSION", "0.5")
BASE_SETTINGS = {"Game/Path": GAME, "Game/SetupSeen": 1, "Mods/GameRoot": GAME, "Mods/Author": "PUDForge",
                 "Mods/ProjectFolder": DEMO + "/Projects", "View/RemasteredArt": 1, "Start/RecentGrid": 1}


def chapters():
    with open(os.path.join(WT, "chapters.json"), encoding="utf-8") as f:
        return json.load(f)


def feature(fid):
    with open(os.path.join(WT, fid + ".json"), encoding="utf-8") as f:
        return json.load(f)


def all_ids(chapter=None):
    return [fid for c in chapters() if not chapter or c["id"] == chapter for fid in c["features"]]


def clip(fid):
    return os.path.join(OUT, "clips", fid + ".mp4")


def expand(v):
    if isinstance(v, str):
        return v.replace("$DEMO", DEMO)
    if isinstance(v, list):
        return [expand(x) for x in v]
    if isinstance(v, dict):
        return {k: expand(x) for k, x in v.items()}
    return v


def reset_demo():
    """The demo folder as the assets have it (nothing else in it)."""
    if os.path.isdir(DEMO):
        shutil.rmtree(DEMO)
    if os.path.isdir(ASSETS):
        shutil.copytree(ASSETS, DEMO)
    else:
        os.makedirs(DEMO)


def run_demo(spec, out):
    """Records spec (a feature's or a setup's JSON) to out with tools/video/demo_video.py."""
    reset_demo()
    # ("remove": paths in the demo folder to take away first, so a clip can show a state from before a setup run)
    for rel in spec.get("remove", []):
        path = os.path.join(DEMO, rel)
        shutil.rmtree(path) if os.path.isdir(path) else os.remove(path)
    demo = {"size": [1600, 1000], "draw_captions": False, "copy": False, "map": expand(spec.get("map")),
            "settings": {**BASE_SETTINGS, **expand(spec.get("settings", {}))}, "steps": expand(spec["steps"])}
    # ("picks": the paths the file and folder dialogs return, in order: a recording never shows a system dialog, whose
    # side pane names the user's own folders)
    demo["args"] = expand(spec.get("args", [])) + [x for pick in expand(spec.get("picks", [])) for x in ("--pick", pick)]
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "demo.json")
        with open(path, "w", encoding="utf-8") as f:
            json.dump(demo, f, ensure_ascii=False)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "demo_video.py"), EXE, path, out])
    if r.returncode:
        sys.exit(f"recording {out} stopped")


def last_frame(video, png):
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-sseof", "-0.3", "-i", video, "-frames:v", "1", png], check=True)


def stitch(args):
    subprocess.run([sys.executable, "-I", os.path.join(HERE, "stitch.py"), *args], check=True)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("cmd", choices=["list", "probe", "record", "sheet", "setup", "feature", "chapter", "tour", "release"])
    p.add_argument("ids", nargs="*")
    p.add_argument("--chapter")
    p.add_argument("--todo", action="store_true")
    a = p.parse_args()
    if a.cmd == "list":
        for c in chapters():
            if a.chapter and c["id"] != a.chapter:
                continue
            print(f"{c['id']} {c['name']}")
            for fid in c["features"]:
                exists = os.path.exists(os.path.join(WT, fid + ".json"))
                f = feature(fid) if exists else {"name": "(no file)", "tags": []}
                state = "recorded" if os.path.exists(clip(fid)) else ("to record" if exists else "to write")
                if not a.todo or state != "recorded":
                    print(f"  {fid} {f['name']:<34} {state:<10} {' '.join(f.get('tags', []))}")
    elif a.cmd == "probe":
        f = feature(a.ids[0])
        n = int(a.ids[1]) if len(a.ids) > 1 else len(f["steps"])
        spec = {**f, "steps": f["steps"][:n] + [{"text": "", "wait": 700}]}
        video = os.path.join(OUT, "probe", f"{a.ids[0]}-{n}.mp4")
        run_demo(spec, video)
        last_frame(video, video[:-4] + ".png")
        print(video[:-4] + ".png")
    elif a.cmd == "sheet":
        # a contact sheet of each recorded clip: a still at the end of each caption (<out>/sheets/<id>.png)
        os.makedirs(os.path.join(OUT, "sheets"), exist_ok=True)
        for fid in a.ids:
            v = clip(fid)
            with open(v[:-4] + ".captions.tsv", encoding="utf-8-sig") as f:
                times = [int(line.split("\t")[0]) / 1000 for line in f if line.strip()]
            with tempfile.TemporaryDirectory() as tmp:
                pngs = []
                for k, t in enumerate(times[1:]):
                    png = os.path.join(tmp, f"{k}.png")
                    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-ss", f"{max(0, t - 0.25):.2f}", "-i", v, "-frames:v", "1",
                                    "-vf", "scale=800:-1", png], check=True)
                    pngs.append(png)
                n = len(pngs)
                cols = 2 if n > 1 else 1
                pngs += [pngs[-1]] * ((-n) % cols)
                inputs = [x for p_ in pngs for x in ("-i", p_)]
                rows = [f"{''.join(f'[{r * cols + c}]' for c in range(cols))}hstack={cols}[r{r}]" if cols > 1 else f"[{r}]copy[r{r}]"
                        for r in range(len(pngs) // cols)]
                nr = len(rows)
                graph = ";".join(rows) + (f";{''.join(f'[r{r}]' for r in range(nr))}vstack={nr}" if nr > 1 else "")
                out = os.path.join(OUT, "sheets", fid + ".png")
                subprocess.run(["ffmpeg", "-loglevel", "error", "-y", *inputs, "-filter_complex", graph, *(["-map", "[r0]"] if nr == 1 else []), out], check=True)
                print(out)
    elif a.cmd == "setup":
        with open(os.path.join(WT, "setup", a.ids[0] + ".json"), encoding="utf-8") as f:
            spec = json.load(f)
        video = os.path.join(OUT, "setup", a.ids[0] + ".mp4")
        run_demo(spec, video)
        # (what the run made goes back into the assets: the next runs start from it)
        for rel in spec.get("keep", []):
            src, dst = os.path.join(DEMO, rel), os.path.join(ASSETS, rel)
            if os.path.isdir(dst):
                shutil.rmtree(dst)
            shutil.copytree(src, dst) if os.path.isdir(src) else shutil.copy2(src, dst)
            print("kept", rel)
    elif a.cmd == "record":
        ids = all_ids(a.chapter) if (a.chapter or a.todo) else a.ids
        for fid in ids:
            if a.todo and os.path.exists(clip(fid)):
                continue
            run_demo(feature(fid), clip(fid))
            print("recorded", fid)
    elif a.cmd == "feature":
        for fid in a.ids:
            f = feature(fid)
            os.makedirs(os.path.join(OUT, "features"), exist_ok=True)
            stitch(["--feature", f["name"], "--number", fid, "--line", f["card"], *(["--label", "New"] if "new" in f.get("tags", []) else []),
                    "--out", os.path.join(OUT, "features", fid + ".mp4"), clip(fid)])
    elif a.cmd == "chapter":
        cs = {c["id"]: c for c in chapters()}
        for cid in a.ids or list(cs):
            c = cs[cid]
            ids = [fid for fid in c["features"] if os.path.exists(clip(fid))]
            os.makedirs(os.path.join(OUT, "chapters"), exist_ok=True)
            stitch(["--category", c["name"], "--number", cid, "--items", "|".join(feature(fid)["name"] for fid in ids)[:400],
                    "--out", os.path.join(OUT, "chapters", cid + ".mp4"), *[clip(fid) for fid in ids]])
    elif a.cmd == "tour":
        parts = [os.path.join(OUT, "chapters", c["id"] + ".mp4") for c in chapters()]
        parts = [x for x in parts if os.path.exists(x)]
        with tempfile.TemporaryDirectory() as tmp:
            intro, end = os.path.join(tmp, "intro.mp4"), os.path.join(tmp, "end.mp4")
            cards = os.path.join(HERE, "make_cards.py")
            for kind, out, extra in (("title", intro, ["--version", VERSION, "--sub", "The walkthrough",
                                                      "--items", "|".join(c["name"] for c in chapters())]),
                                     ("end", end, ["--version", VERSION])):
                png = out[:-4] + ".png"
                subprocess.run([sys.executable, "-I", cards, kind, png, *extra], check=True, capture_output=True)
                subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-loop", "1", "-t", "4", "-i", png, "-vf",
                                "fps=30,fade=t=in:d=0.35,fade=t=out:st=3.65:d=0.35,format=yuv420p", "-c:v", "libx264", "-crf", "21", out], check=True)
            lst = os.path.join(tmp, "list.txt")
            with open(lst, "w", encoding="utf-8") as f:
                for x in [intro, *parts, end]:
                    f.write("file '" + x.replace("\\", "/") + "'\n")
            out = os.path.join(OUT, "walkthrough.mp4")
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", lst, "-c:v", "libx264",
                            "-crf", "21", "-preset", "slow", "-pix_fmt", "yuv420p", "-r", "30", "-movflags", "+faststart", out], check=True)
            print(out)
    elif a.cmd == "release":
        ids = [fid for fid in all_ids() if "new" in feature(fid).get("tags", []) and "release" in feature(fid).get("tags", [])
               and os.path.exists(clip(fid))]
        stitch(["--version", VERSION, "--items", "|".join(dict.fromkeys(feature(fid).get("chip", feature(fid)["name"]) for fid in ids)),
                "--out", os.path.join(OUT, "whats-new.mp4"), *[clip(fid) for fid in ids]])


if __name__ == "__main__":
    main()
