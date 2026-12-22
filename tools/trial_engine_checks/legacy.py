"""在独立桌面逐例导入、准备和求解旧算例。仅对临时工作副本执行。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import time
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from run_measurement_trial import run

INDUSTRY = ("典型工业算例库", "刚柔算例", "在线算例", "机构算例", "机电液算例",
            "活塞式压气机算例", "航天算例", "航空算例", "车辆算例")


def cases(root):
    for p in sorted((root / "examples").glob("*.mxmotion")):
        yield "examples", p
    docs = root / "docs" / "examples"
    for p in sorted(docs.glob("*.zip")):
        yield "zip", p
    for p in sorted((docs / "json_templates").glob("*.motion.json")):
        yield "templates", p
    for p in sorted((root / "UG算例").rglob("*.motion.json")):
        yield "ug", p
    for group in INDUSTRY:
        folder = root / group
        for p in sorted([*folder.rglob("*.motion.json"), *folder.rglob("凸轮机构.json")]):
            yield "industry", p


def stage(root, group, path, out):
    # ZIP 仅提取首个工程和配套资源，不读写原压缩包中的附带脚本。
    if group == "zip":
        target = out / "input" / path.stem
        with zipfile.ZipFile(path) as z:
            for member in z.infolist():
                suffix = Path(member.filename).suffix.lower()
                if suffix not in (".json", ".step", ".stp", ".fmu", ".csv", ".mnf"):
                    continue
                dest = (target / member.filename).resolve()
                if target.resolve() not in dest.parents:
                    raise ValueError("压缩包路径无效")
                dest.parent.mkdir(parents=True, exist_ok=True)
                with z.open(member) as src, dest.open("wb") as dst:
                    shutil.copyfileobj(src, dst)
        projects = sorted(target.rglob("*.motion.json"))
        if not projects:
            raise ValueError("缺少 .motion.json")
        return projects[0]
    if group == "examples":
        target = out / "input"
        target.mkdir()
        return Path(shutil.copy2(path, target))
    # 保留相对资源的目录层级。模型、STEP、MNF 和表格分别复制，不用链接。
    source_dir = path.parent
    dest_dir = out / "input" / source_dir.relative_to(root)
    shutil.copytree(source_dir, dest_dir)
    return dest_dir / path.name


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--app", type=Path, help="已部署的 MxMotion 目录，含 bin/MxMotion.exe")
    ap.add_argument("--root", type=Path, default=Path(os.environ.get("MX_CASES_STAGE") or ROOT),
                    help="旧例结构目录。可由 motioncases.py stage --suite legacy 提取")
    ap.add_argument("--out", type=Path)
    ap.add_argument("--only", default="", help="逗号分隔的两位编号、分组或相对路径片段")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--full", action="store_true", help="行业算例也使用完整时长")
    ap.add_argument("--timeout", type=int, default=240, help="单例超时秒数")
    args = ap.parse_args()
    root = args.root.resolve()
    if not root.is_dir():
        ap.error(f"旧例目录不存在 {root}")
    selected = []
    filters = [f.strip() for f in args.only.split(",") if f.strip()]
    for index, (group, path) in enumerate(cases(root), 1):
        key = f"{index:02}"
        rel = path.relative_to(root).as_posix()
        groups = ("examples", "zip", "templates", "ug", "industry")
        if filters and not any(f == key if f.isdigit() else (f == group if f in groups else f in rel)
                               for f in filters):
            continue
        selected.append((key, group, path, rel))
        if args.list:
            print(key, group, rel)
    if not selected:
        ap.error("未找到匹配的旧例")
    if args.list:
        return 0
    if not args.app or not (args.app / "bin" / "MxMotion.exe").is_file():
        ap.error("--app 应指向已部署的 MxMotion 目录")
    out = (args.out or ROOT / ".local" / time.strftime("legacy-%Y%m%d-%H%M%S")).resolve()
    for src in [args.app, *(p.parent for _, _, p, _ in selected)]:
        if src.resolve() in out.parents:
            ap.error("输出目录不得位于程序或旧例目录内")
    out.mkdir(parents=True, exist_ok=False)
    app = out / "MxMotion"
    shutil.copytree(args.app, app)
    for dll in ("MxExt_Motion.dll", "motionengine.dll", "MotionEngine_modal.dll"):
        path = app / "bin" / dll
        if path.is_file():
            print(dll, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    os.environ.pop("MX_LEGACY_FULL", None)
    if args.full:
        os.environ["MX_LEGACY_FULL"] = "1"
    failed = 0
    with (out / "results.jsonl").open("w", encoding="utf-8") as summary:
        for key, group, path, rel in selected:
            print(key, rel, flush=True)
            work = out / key
            work.mkdir()
            start = time.monotonic()
            item = {"id": key, "group": group, "model": rel, "ok": False}
            try:
                project = stage(root, group, path, work)
                os.environ["MX_LEGACY_MODEL"] = str(project)
                os.environ["MX_LEGACY_GROUP"] = group
                item["ok"] = run(app, work, ["--trial-legacy"], args.timeout) == 0
            except (OSError, ValueError, zipfile.BadZipFile) as exc:
                item["error"] = str(exc)
                print("FAIL", exc, flush=True)
            log = work / "legacy.txt"
            if log.is_file():
                item["log"] = log.read_text(encoding="utf-8").splitlines()
            failed += int(not item["ok"])
            item["seconds"] = round(time.monotonic() - start, 3)
            summary.write(json.dumps(item, ensure_ascii=False) + "\n")
            summary.flush()
    print("共", len(selected), "通过", len(selected) - failed, "失败", failed)
    return int(failed > 0)


if __name__ == "__main__":
    sys.exit(main())
