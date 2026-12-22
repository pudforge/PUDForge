"""A release video from the demo clips (tools/video/demo_video.py with "draw_captions": false): the title card, each clip with
its captions as caption bars (from <clip>.captions.tsv), then the end card. Cards: cards.html, rendered by make_cards.py.

    python -I tools/video/stitch.py --version 0.2.0 --out whats-new.mp4 <clip.mp4>... [--items "Overlays|Map only|..."]
    python -I tools/video/stitch.py --category "Paint terrain" --number 01 --out 01.mp4 <clip.mp4>... [--items ...]

    python -I tools/video/stitch.py --feature "Ramps" --number 01.08 --line "One line" --out 01.08.mp4 <clip.mp4>...

With --feature (one feature's short video, from tools/video/showcase.py), a short card with the feature's name,
number and one line comes first, and there is no end card.
With --category (a feature showcase video: the website's Features section and the tour video), the title card has the
feature's name and number in place of the version, and there is no end card.

Each clip runs from its first caption (less a moment) to its end; a caption bar fades in when its caption starts and
out when the next one does. Segments fade from and to black. The clips must be 1600 x 1016 (the demo tool's size).
"""
import argparse
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_cards  # noqa: E402

W, H, FPS = 1600, 1016, 30
TITLE_S, FEATURE_S, END_S, FADE = 4.2, 1.8, 3.0, 0.35


def captions(clip):
    """[(seconds, label, text)] of a clip; the last one (an empty text) is the clip's end."""
    out = []
    with open(os.path.splitext(clip)[0] + ".captions.tsv", encoding="utf-8-sig") as f:
        for line in f:
            ms, label, text = (line.rstrip("\n").split("\t") + ["", ""])[:3]
            out.append((int(ms) / 1000, label, text))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("clips", nargs="+")
    p.add_argument("--version")
    p.add_argument("--category", help="a feature showcase video: the feature's name (no end card)")
    p.add_argument("--number", help="the feature's number, with --category or --feature")
    p.add_argument("--feature", help="one feature's short video: the feature's name (a short card, no end card)")
    p.add_argument("--line", help="the feature card's one line, with --feature")
    p.add_argument("--label", help="New or Experimental on the feature card, with --feature")
    p.add_argument("--out", required=True)
    p.add_argument("--items", help="the clips' names on the title card, with |")
    a = p.parse_args()
    if not a.version and not a.category and not a.feature:
        p.error("--version, --category or --feature is needed")
    title_s = FEATURE_S if a.feature else TITLE_S
    with tempfile.TemporaryDirectory() as tmp:
        # each segment is encoded on its own and the segments joined after: one graph of every clip and caption runs
        # ffmpeg out of memory past about 15 clips
        segments = []

        def encode(inputs, chains, last):
            out = os.path.join(tmp, f"seg{len(segments):03d}.mp4")
            graph = ";".join(chains)
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", *inputs, "-filter_complex", graph, "-map", f"[{last}]",
                            "-r", str(FPS), "-c:v", "libx264", "-preset", "fast", "-crf", "14", "-pix_fmt", "yuv420p", out], check=True)
            segments.append(out)

        if a.feature:
            # a feature's card: there from the first frame (a video's preview is its first frame), with a slow push in
            title = make_cards.render("feature", os.path.join(tmp, "title.png"), category=a.feature, number=a.number,
                                      text=a.line, label=a.label)
            encode(["-loop", "1", "-t", f"{title_s}", "-i", title],
                   [f"[0:v]scale={W * 2}:{H * 2},zoompan=z='1+0.035*on/({title_s}*{FPS})':x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)'"
                    f":d=1:s={W}x{H}:fps={FPS},fade=t=out:st={title_s - FADE}:d={FADE},setsar=1,format=yuv420p[s]"], "s")
        else:
            # the title card, animated (make_cards.title_frames): the logo comes into focus, then the texts fade up
            frames = os.path.join(tmp, "title")
            os.makedirs(frames)
            pattern = make_cards.title_frames(frames, title_s, FPS, version=a.version, items=a.items, category=a.category,
                                              number=a.number)
            encode(["-framerate", str(FPS), "-i", pattern],
                   [f"[0:v]scale={W}:{H},fps={FPS},fade=t=out:st={title_s - FADE}:d={FADE},setsar=1,format=yuv420p[s]"], "s")
        for k, clip in enumerate(a.clips, 1):
            caps = captions(clip)
            texts = [c for c in caps if c[2]]
            start, stop = max(0.0, texts[0][0] - 0.4), caps[-1][0] + 0.2
            dur = stop - start
            inputs = ["-ss", f"{start:.2f}", "-t", f"{dur:.2f}", "-i", clip]
            chains = [f"[0:v]scale={W}:{H},setsar=1,fps={FPS},setpts=PTS-STARTPTS[c0]"]
            cur = "c0"
            for j, (t, label, text) in enumerate(texts):
                t0 = t - start
                t1 = (texts[j + 1][0] if j + 1 < len(texts) else caps[-1][0]) - start
                png = make_cards.render("caption", os.path.join(tmp, f"cap{k}_{j}.png"), text=text, label=label)
                inputs += ["-loop", "1", "-t", f"{t1 - t0:.2f}", "-i", png]
                fade_out = max(0.0, t1 - t0 - 0.2)
                chains.append(f"[{j + 1}:v]format=rgba,fade=t=in:d=0.25:alpha=1,fade=t=out:st={fade_out:.2f}:d=0.2:alpha=1,"
                              f"setpts=PTS-STARTPTS+{t0:.2f}/TB[o{j}]")
                chains.append(f"[{cur}][o{j}]overlay=0:0:eof_action=pass[c{j + 1}]")
                cur = f"c{j + 1}"
            chains.append(f"[{cur}]fade=t=in:d={FADE},fade=t=out:st={dur - FADE:.2f}:d={FADE},format=yuv420p[s]")
            encode(inputs, chains, "s")
        if not a.category and not a.feature:
            end = make_cards.render("end", os.path.join(tmp, "end.png"), version=a.version)
            encode(["-loop", "1", "-t", f"{END_S}", "-i", end],
                   [f"[0:v]scale={W}:{H},fps={FPS},fade=t=in:d={FADE},setsar=1,format=yuv420p[s]"], "s")
        lst = os.path.join(tmp, "list.txt")
        with open(lst, "w", encoding="utf-8") as f:
            f.writelines("file '" + x.replace("\\", "/") + "'\n" for x in segments)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", lst, "-r", str(FPS),
                        "-c:v", "libx264", "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p", "-movflags", "+faststart", a.out], check=True)
    print(a.out)


if __name__ == "__main__":
    main()
