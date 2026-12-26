"""Measure the same 120 simulated frames with and without subpixel placement on D3D11 WARP."""
import argparse
import csv
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from PIL import Image, ImageChops, ImageDraw, ImageFont

FRAMES = range(20, 140)
BOXES = ((200, 216, 360, 264), (200, 492, 360, 580), (720, 344, 1040, 616))
MODES = ("OFF (subpixel=0, integer snap)", "ON (subpixel=1, subpixel)")
COLORS = ("#ffad69", "#53e3ce")
INK, MUTED, BG, GRID = "#f1f6ff", "#9cacc4", "#0a1120", "#24354d"


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def fixture(root):
    script = root / "script"
    script.mkdir(parents=True, exist_ok=True)
    # No item sprites are drawn, but stage startup still loads these two sheets.
    system = root / "resource/img"
    system.mkdir(parents=True, exist_ok=True)
    for name in ("Item", "Digit"):
        Image.new("RGBA", (16, 16)).save(system / f"System_Stg_{name}.png")
    (root / "th_dnh.def").write_text("package.script.main=package.dnh\nscreen.width=640\nscreen.height=480\n")
    (root / "package.dnh").write_text("""#TouhouDanmakufu[Package]
#Title["Subpixel motion"]
#Text["Controlled shot capture"]
#Player["./player.txt"]
let started=false;
@Initialize {}
@MainLoop {
    if (!started) {
        started=true;
        let root=GetCurrentScriptDirectory();
        InitializeStageScene();
        SetStageIndex(1);
        SetStageMainScript(root ~ "script/main.dnh");
        SetStagePlayerScript(root ~ "player.txt");
        StartStageScene();
    }
    yield;
}
""")
    (root / "player.txt").write_text("""#TouhouDanmakufu[Player]
#ID["pilot"]
#Title["Pilot"]
#Text["No input"]
@Initialize {}
@MainLoop {}
""")
    (script / "main.dnh").write_text("""#TouhouDanmakufu[Stage]
#Title["Slow shots"]
#Text["Horizontal, diagonal and ring"]
#System[""]
@Initialize {
    SetStgFrame(0,0,640,480,0,99);
    LoadEnemyShotData(GetCurrentScriptDirectory() ~ "shot_data.dnh");
    CreateShotA1(120,120,0.25,0,1,0);
    CreateShotA1(120,260,0.25,31,2,0);
    ascent(i in 0..12) { Ring(i*30); }
}
task Ring(angle) {
    let id=CreateShotA1(440+56*cos(angle),240+56*sin(angle),0,0,1,0);
    loop {
        ObjMove_SetPosition(id,440+56*cos(angle),240+56*sin(angle));
        angle+=0.4;
        yield;
    }
}
@MainLoop {yield;}
""")
    (script / "shot_data.dnh").write_text("""#UserShotData
shot_image="./shot_sheet.png"
ShotData { id=1 rect=(0,0,16,16) collision=1 }
ShotData { id=2 rect=(16,0,32,16) collision=1 }
""")
    # Supersample only the source atlas. Captured pixels are never smoothed.
    sheet = Image.new("RGBA", (256, 128))
    for x in range(256):
        for y in range(128):
            u, v = ((x % 128) - 63.5) / 8, (y - 63.5) / 8
            if x < 128:
                r = math.hypot(u, v)
                g = round(255 * min(1, max(0, 4.5 - r)))
                color = (255, g, g)
            else:
                r = math.hypot(u * 3, v)
                color = (240 if r < 3 else 0, 250, 255)
            sheet.putpixel((x, y), (*color, round(255 * min(1, max(0, (7.5 - r) / 2)))))
    sheet.resize((32, 16), Image.Resampling.LANCZOS).save(script / "shot_sheet.png")


def capture(root, frames, mode):
    prefix = frames / f"capture{mode}.bmp"
    command = [root / "dnc.exe", "--headless", "--mute=1", "--warp-render", "--warp-scale", "2",
               "--backend=d3d11", "--filter=sharp_bilinear", "--sprite_filter=bicubic", "--cas=0",
               "--fxaa=0", f"--subpixel={mode}", "--frames", str(FRAMES.stop - 1), "--dump-frame", prefix]
    for frame in FRAMES:
        command.extend(("--capture-frame", str(frame)))
    env = {k: v for k, v in os.environ.items() if not k.startswith("DNC_")}
    env.update(DNC_NO_UPDATE="1", DNC_ORDER_SEED="12345")
    log = root / "dnc.log"
    log.unlink(missing_ok=True)
    result = subprocess.run(command, cwd=root, env=env, capture_output=True, timeout=240,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    text = (result.stdout + result.stderr).decode("utf8", "replace")
    detail = log.read_text(encoding="utf8", errors="replace") if log.exists() else ""
    (root.parent / f"capture{mode}.log").write_text(text + "\n" + detail, encoding="utf8")
    roots = detail.count("[/]")
    errors = re.findall(r"\[ERROR\]|script (?:error|failure)|runtime error:|スクリプトエラー|エラーが発生",
                        text + detail, re.I)
    print(f"subpixel={mode} exit={result.returncode} root_errors={roots} script_errors={len(errors)}", flush=True)
    require(not (result.returncode or roots or errors) and "Application finalized." in detail
            and f"headless frames={FRAMES.stop - 1} " in text and "state=running" in text
            and "warp backend=d3d11 " in text and " is_warp=1 " in text and " debug_error_count=0 " in text
            and f"sprite_filter=bicubic filter=sharp_bilinear subpixel={mode} separate_text=1 cas=0 " in detail
            and " fxaa=0 " in detail, f"Invalid capture, see capture{mode}.log")
    images = []
    for n in FRAMES:
        with Image.open(f"{prefix}.f{n}.bmp") as image:
            require(image.size == (1280, 960), f"Unexpected resolution {image.size}")
            images.append(tuple(image.crop(box).convert("RGB") for box in BOXES))
    return images


def centroid(image, box):
    gray = image.convert("L")
    total = sx = sy = 0
    for i, weight in enumerate(gray.tobytes()):
        if weight:
            y, x = divmod(i, gray.width)
            total += weight
            sx += x * weight
            sy += y * weight
    require(total > 0, f"No shot in {box}")
    return box[0] + sx / total + .5, box[1] + sy / total + .5


def residual(values):
    middle = (len(values) - 1) / 2
    mean = sum(values) / len(values)
    times = [i - middle for i in range(len(values))]
    slope = sum(t * v for t, v in zip(times, values)) / sum(t*t for t in times)
    return sum((v - mean - slope*t)**2 for t, v in zip(times, values)) / len(values)


def metrics(points):
    x, y = zip(*points)
    dx, dy = x[-1] - x[0], y[-1] - y[0]
    steps = [b - a for a, b in zip(x, x[1:])]
    return dict(dx=dx, dy=dy, distance=math.hypot(dx, dy), angle=math.degrees(math.atan2(dy, dx)),
                rms=math.sqrt(residual(x)), rms2d=math.sqrt(residual(x) + residual(y)),
                stall=sum(abs(d) < .08 for d in steps) / len(steps), peak=max(map(abs, steps)))


def measure(groups, out):
    series = [[[centroid(frame[j], BOXES[j]) for frame in group] for j in range(2)] for group in groups]
    diff = [sum(v != 0 for v in ImageChops.difference(a[2], b[2]).convert("L").tobytes())
            for a, b in zip(*groups)]
    with (out / "subpixel_metrics.csv").open("w", newline="", encoding="utf8") as stream:
        table = csv.writer(stream, lineterminator="\n")
        table.writerow(("frame", "subpixel", "A_x", "A_y", "A_step", "B_x", "B_y", "B_step", "C_changed_pixels"))
        for i, n in enumerate(FRAMES):
            for mode, (a, b) in enumerate(series):
                table.writerow((n, mode, *a[i], a[i][0] - a[i-1][0] if i else "",
                                *b[i], b[i][0] - b[i-1][0] if i else "", diff[i]))
    a, b = [[metrics(group[j]) for group in series] for j in range(2)]
    for label, data in zip("AB", (a, b)):
        for mode, row in enumerate(data):
            print(label, mode, " ".join(f"{key}={v:.6f}" for key, v in row.items()))
    print("C changed pixels", min(diff), max(diff))
    for row in a:
        require(abs(row["dx"] - 59.5) <= 2.5, "A displacement")
    for row in b:
        for key, expected in (("dx", 51), ("dy", 30.64), ("distance", 59.5), ("angle", 31)):
            require(abs(row[key] - expected) <= 2.5, f"B {key}")
    for label, pair, key, limit, factor in (("A", a, "rms", .15, 4), ("B", b, "rms2d", .20, 3.5)):
        ratio = pair[0][key] / max(pair[1][key], 1e-6)
        print(f"{label} improvement={ratio:.2f}x")
        require(pair[1][key] < limit and ratio >= factor, f"{label} residual")
    require(a[0]["rms"] > .45 and a[0]["stall"] >= .65 and a[1]["stall"] <= .05, "A stalls")
    require(a[0]["peak"] >= 1.5 and a[1]["peak"] <= .85, "A peak step")
    require(min(diff) > 0, "Ring has identical frames")
    return series, a, b


def font(size, face="segoeui"):
    return ImageFont.truetype(str(Path(os.environ["WINDIR"]) / "Fonts" / (face + ".ttf")), size)


def summary(out, series, a, b):
    canvas = Image.new("RGB", (1440, 950), BG)
    pen = ImageDraw.Draw(canvas)
    bold, regular, small = font(26, "segoeuib"), font(21), font(18)
    pen.text((56, 28), "Slow-shot motion    /    120 frames at 2x scale", INK, font(40, "segoeuib"))
    pen.text((58, 91), "D3D11 WARP     1280 x 960     Bicubic sprites     Sharp bilinear     CAS and FXAA off", MUTED, regular)
    for mode, color in enumerate(COLORS):
        left = 58 + mode * 686
        pen.text((left, 148), MODES[mode], color, bold)
        pen.text((left, 195), f"A   RMS {a[mode]['rms']:.4f} px     Stalls {a[mode]['stall']:.1%}     "
                 f"Peak {a[mode]['peak']:.3f} px", INK, regular)
        pen.text((left, 231), f"B   2D RMS {b[mode]['rms2d']:.4f} px     Distance {b[mode]['distance']:.2f} px"
                 f"     {b[mode]['angle']:.2f} deg", INK, regular)

    def plot(top, title, values, low, high, ticks):
        pen.text((58, top), title, INK, bold)
        x0, x1, y0, y1 = 120, 1360, top + 60, top + 243

        def xy(i, v):
            return x0 + (x1 - x0)*i/(len(values[0])-1), y1 - (y1-y0)*(v-low)/(high-low)

        for tick in ticks:
            _, y = xy(0, tick)
            pen.line((x0, y, x1, y), GRID, 2)
            pen.text((x0-16, y), str(tick), MUTED, small, anchor="rm")
        for i in range(0, len(values[0]), 10):
            x, _ = xy(i, 0)
            pen.line((x, y0, x, y1), GRID)
            pen.text((x, y1+12), str(FRAMES[-len(values[0])+i]), MUTED, small, anchor="mt")
        for color, row in zip(COLORS, values):
            pen.line([xy(i, v) for i, v in enumerate(row)], color, 3)

    x = [[p[0] for p in group[0]] for group in series]
    plot(298, "A     Horizontal centroid displacement (px)", [[v-r[0] for v in r] for r in x], -1, 61, range(0, 61, 15))
    plot(610, "A     Change from preceding frame (px)", [[v-u for u, v in zip(r, r[1:])] for r in x],
         -.1, 2.1, (0, .5, 1, 1.5, 2))
    pen.text((1360, 909), "Capture frame", MUTED, small, anchor="rt")
    canvas.save(out / "subpixel_summary.png")


def video(out, frames, groups, series):
    bold, regular, mono = font(27, "segoeuib"), font(20, "segoeuib"), font(18, "consola")
    for i, n in enumerate(FRAMES):
        page = Image.new("RGB", (1376, 1368), BG)
        pen = ImageDraw.Draw(page)
        pen.text((32, 18), "DNC    /    SLOW SHOTS     0.25 logical px per frame", INK, regular)
        pen.text((1344, 18), f"D3D11 WARP    2x scale      FRAME {n:03d}", MUTED, regular, anchor="rt")
        pen.line((32, 58, 1344, 58), GRID, 2)
        for mode, color in enumerate(COLORS):
            x = 32 + 672*mode
            pen.text((x, 72), MODES[mode], color, bold)
            for j, (title, top, zoom) in enumerate((("A   Horizontal   /   4x", 160, 4),
                                                    ("B   31 deg   /   4x", 400, 4),
                                                    ("C   Ring   /   2x         12 shots     +0.4 deg per frame", 800, 2))):
                pen.text((x, top-34), title, MUTED, regular)
                if j < 2:
                    points = series[mode][j]
                    cx, cy = points[i]
                    dx = f"{cx - points[i-1][0]:+.3f}" if i else "  --  "
                    pen.text((x+638, top-32), f"({cx:.2f}, {cy:.2f})   dx {dx} px", INK, mono, anchor="rt")
                crop = groups[mode][i][j]
                page.paste(crop.resize((crop.width*zoom, crop.height*zoom), Image.Resampling.NEAREST), (x, top))
        page.save(frames / f"pair{i:03d}.png")
    for fps, filename in ((60, "subpixel_compare_60fps.mp4"), (15, "subpixel_compare_slowmo_15fps.mp4")):
        path = out / filename
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", str(fps), "-i", frames / "pair%03d.png",
                        "-frames:v", str(len(FRAMES)), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "14",
                        "-movflags", "+faststart", path], check=True)
        result = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0", "-count_frames",
                                          "-show_entries", "stream=codec_name,pix_fmt,r_frame_rate,nb_read_frames",
                                          "-of", "json", path])
        stream = json.loads(result)["streams"][0]
        require(path.stat().st_size and stream["codec_name"] == "h264" and stream["pix_fmt"] == "yuv420p"
                and stream["r_frame_rate"] == f"{fps}/1" and int(stream["nb_read_frames"]) == len(FRAMES), stream)
        print(filename, stream)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path("build/bin/dnc.exe"))
    parser.add_argument("--out", type=Path, default=Path("build/tmp/subpixel-proof"))
    parser.add_argument("--keep-frames", action="store_true")
    parser.add_argument("--no-video", action="store_true")
    args = parser.parse_args()
    out = args.out.resolve()
    root = out / "fixture"
    fixture(root)
    exe = root / "dnc.exe"
    require(not exe.exists(), f"Fixture executable already exists: {exe}")
    with tempfile.TemporaryDirectory(dir=out) as temp:
        frames = Path(temp)
        shutil.copyfile(args.exe, exe)
        try:
            invalid = subprocess.run([exe, "--headless", "--frames", "1", "--mute=1", "--subpixel=bogus"],
                                     cwd=root, timeout=30, env=dict(os.environ, DNC_NO_UPDATE="1"),
                                     creationflags=subprocess.CREATE_NO_WINDOW, capture_output=True)
            require(invalid.returncode == 1, "Invalid --subpixel value did not return SDL_APP_FAILURE")
            groups = [capture(root, frames, mode) for mode in range(2)]
        finally:
            exe.unlink()
        series, a, b = measure(groups, out)
        summary(out, series, a, b)
        if not args.no_video:
            video(out, frames, groups, series)
        if args.keep_frames:
            dest = out / "frames"
            dest.mkdir(exist_ok=True)
            for item in frames.iterdir():
                item.replace(dest / item.name)
    print(f"PASS  {out}")


if __name__ == "__main__":
    main()
