"""将私有桌面的 Qt 事件帧按时间表封装为 原尺寸视频，保留可复核的点击轨迹。"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


def screen(folder):
    with (folder / "00001.png").open("rb") as src:
        dimensions = struct.unpack(">II",src.read(24)[16:])
    if dimensions not in ((2560,1600), (1920,1080)):
        raise ValueError(f"{folder}: 桌面分辨率不匹配")
    return dimensions


def validate(folder):
    width,height = screen(folder)
    with (folder / "events.tsv").open(encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    if not rows:
        raise ValueError(f"{folder}: 事件为空")
    state = False
    handle = False
    previous = 0
    duration = 0
    count = 0
    for index, row in enumerate(rows, 1):
        event = row["event"]
        x, y, ms, t = map(int, (row[k] for k in ("x", "y", "duration_ms", "elapsed_ms")))
        if int(row["index"]) != index or t < previous or ms <= 0:
            raise ValueError(f"第 {index} 帧的编号或时间顺序错误")
        previous = t
        duration += ms
        with (folder / f"{index:05}.png").open("rb") as f:
            header = f.read(24)
        if header[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack(">II", header[16:]) != (width, height):
            raise ValueError(f"第 {index} 帧格式或尺寸不对")
        if not 0 <= x < width or not 0 <= y < height:
            raise ValueError(f"第 {index} 帧指针在窗口外")
        if event in ("press", "release", "double"):
            if event == "release" and not state or event != "release" and state:
                raise ValueError(f"第 {index} 帧按键时序错误")
            state = event != "release"
            count += int(state)
            left, top, w, h = (int(row[k]) for k in ("left", "top", "width", "height"))
            dragged_handle = (event == "release" and handle and row["widget"] == "QSplitterHandle")
            if not dragged_handle and not (left <= x < left+w and top <= y < top+h):
                raise ValueError(f"第 {index} 帧点击超出目标 {row['widget']}")
            handle = event != "release" and row["widget"] == "QSplitterHandle"
        if int(row["down"]) != state:
            raise ValueError(f"第 {index} 帧鼠标按压状态不一致")
    if state or not count:
        raise ValueError("缺少按下或释放事件")
    return rows, duration, count


def render(folder, target, ffmpeg=None):
    rows, duration, count = validate(folder)
    if not ffmpeg:
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            from imageio_ffmpeg import get_ffmpeg_exe
            ffmpeg = get_ffmpeg_exe()
    target = target.resolve()
    target.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.NamedTemporaryFile(dir=folder, mode="w", encoding="ascii", suffix=".txt", delete=False) as f:
        for i, row in enumerate(rows, 1):
            f.write(f"file {i:05}.png\nduration {int(row['duration_ms'])*.001:.3f}\n")
        f.write(f"file {len(rows):05}.png\n")
    partial = target.with_suffix(".part.mp4")
    try:
        subprocess.run([ffmpeg, "-nostdin", "-loglevel", "error", "-y", "-f", "concat", "-safe", "1",
                        "-i", f.name, "-an", "-vf", "fps=25,format=yuv420p", "-c:v", "libx264",
                        "-frames:v", str(round(duration/40)), "-threads", "6", "-preset", "fast", "-crf", "15", "-movflags", "+faststart",
                        str(partial)], check=True)
        # 完整解码核对实际帧数。所有展示帧均取自窗口和视口，不插值。
        trace = subprocess.check_output([ffmpeg, "-nostdin", "-v", "error", "-xerror", "-threads", "4",
                                         "-i", str(partial), "-progress", "-", "-f", "null", "-"], text=True)
        nframes = int([line.split("=")[1] for line in trace.splitlines() if line.startswith("frame=")][-1])
        if nframes != round(duration/40):
            raise ValueError(f"时间表为 {duration} ms，解码为 {nframes} 帧")
        os.replace(partial, target)
    finally:
        Path(f.name).unlink(missing_ok=True)
        partial.unlink(missing_ok=True)
    shutil.copyfile(folder / "events.tsv", target.with_suffix(".events.tsv"))
    info = {"screen": list(screen(folder)), "events": len(rows), "pressReleasePairs": count, "source": folder.name,
            "frames": nframes, "fps": 25, "seconds": nframes/25., "sha256": hashlib.sha256(target.read_bytes()).hexdigest()}
    target.with_suffix(".json").write_text(json.dumps(info, ensure_ascii=False, indent=2), encoding="utf-8")
    print(target.name, info["seconds"], "s", count, "次按下并释放", nframes, "帧")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("frames", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg")
    args = parser.parse_args()
    render(args.frames, args.output, args.ffmpeg)
