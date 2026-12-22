"""从开发仓库定位可信的本地 MotionCases 库。调用时保留执行者的工作目录。"""
import argparse
import os
from pathlib import Path
import subprocess
import sys

PRODUCT = Path(__file__).resolve().parents[1]
PORT = "main"


def library(explicit):
    if explicit:
        return Path(explicit).expanduser().resolve()
    override = os.environ.get("MOTION_CASES_ROOT", "").strip()
    if override:
        return Path(override).expanduser().resolve()
    # 服务器启用后优先按本工作树的子模块提交取数。现阶段两端共用同级本地库。
    mounted = PRODUCT / "motioncases"
    return mounted if mounted.exists() else PRODUCT.parent / "motioncases"


def main(argv=None):
    ap = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    ap.add_argument("--root", type=Path)
    args, rest = ap.parse_known_args(argv)
    root = library(args.root)
    tool = root / "tools/cases.py"
    if not tool.is_file() or not (root / "catalog/manifest.json").is_file():
        ap.error(f"算例库缺失或不完整 {root}。可用 --root 或 MOTION_CASES_ROOT 明确指定。")
    if not rest or rest[0] in ("-h", "--help"):
        print("使用 --root 指定算例库。默认使用本端，run 和 solve 的默认软件目录为 dist。", flush=True)
        rest = ["--help"]
    if rest[0] in ("stage", "get", "run", "solve") and not any(x.split("=")[0]=="--port" for x in rest):
        rest += ["--port",PORT]
    if rest[0] in ("run", "solve") and not any(x.split("=")[0]=="--runtime" for x in rest):
        rest += ["--runtime",str(PRODUCT/"dist")]
    return subprocess.call([sys.executable, "-B", "-X", "utf8", str(tool), *rest])


if __name__ == "__main__":
    sys.exit(main())
