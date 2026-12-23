"""复算一份有动力学工况的文本模型并导出逐列对照。只读来源，不执行命令文件或外部代码。"""
import argparse
import hashlib
import json
import math
from pathlib import Path

# 仅用于常规动力学。冲击峰值、能量、约束分配、静力与模态须另行验收。
LIMITS = {"mm": .002, "rad": .002, "mm/s": .002, "rad/s": .002,
          "mm/s²": .002, "rad/s²": .002,
          "N": .005, "N·mm": .005}
ABSOLUTE = {"mm": 1.e-4, "rad": 1.e-5}


def digest(path):
    with path.open("rb") as stream:
        sha = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return sha.hexdigest()


def load(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def judge(report, torque_floor=None):
    """保留缺列和不可对照项。近零时不人为放大分母。"""
    issues = list(report["errors"]) + list(report["differences"])
    if not report["complete"] or report.get("interpolated") is not False or report["frames"] < 2:
        issues.append("缺少完整原始时刻")
    columns = []
    for item in report["groups"]:
        name = f"{item['label']}  {item['unit']}"
        unit = item["unit"]
        record = {k: item[k] for k in ("request", "slot", "label", "unit", "frame", "end")}
        record["ok"] = False
        columns.append(record)
        if (item["status"] != "已对照" or item["values"] != report["frames"]
                or item["samples"] != report["frames"]):
            issues.append(f"{name}  未形成完整时程")
            continue
        if unit not in LIMITS:
            issues.append(f"{name}  此单位未指定动力学误差限")
            continue
        if "relativeRms" in item:
            metric, limit = "relativeRms", LIMITS[unit]
        elif unit == "N·mm" and torque_floor is not None:
            metric, limit = "maxDeviation", torque_floor
        elif unit in ABSOLUTE:
            metric, limit = "maxDeviation", ABSOLUTE[unit]
        elif item["maxDeviation"] == 0:
            record.update(ok=True, metric="identical", value=0)
            continue
        else:
            issues.append(f"{name}  参考量接近零，需另定绝对允许误差")
            continue
        val = item[metric]
        record.update(metric=metric, limit=limit, value=val, worstTime=item["worstTime"])
        if not (math.isfinite(val) and 0 <= val < limit):
            issues.append(f"{name}  {metric} = {val:.7g}，要求小于 {limit:g}")
        else:
            record["ok"] = True
    if not columns:
        issues.append("无可对照列")
    return {"ok": not issues, "frames": report["frames"], "columns": columns, "issues": issues}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--app", type=Path, required=True, help="包含 bin 目录的主版运行目录")
    cli.add_argument("--model", type=Path, required=True, help="选择含动力学时程和输出请求的 .acf、.adm 或 .cmd")
    cli.add_argument("--reference", type=Path, required=True, help="相同工况的 .req 或已确认列名和单位的 .csv")
    cli.add_argument("--release-log", type=Path, help="可选的冗余约束日志，按日志计算的结果单独保存")
    cli.add_argument("--max-step", type=float, help="只收紧内部积分上限，单位为秒。保留原始输出时刻")
    cli.add_argument("--output", type=Path, required=True, help="新的输出目录")
    cli.add_argument("--launcher", action="store_true", help="从 MotionLauncher.exe 启动")
    cli.add_argument("--strict", action="store_true", help="原始通道超限、缺失或无法判定时返回非零")
    cli.add_argument("--zero-torque-limit", type=float, help="预先确定的近零矩最大绝对差，单位 N·mm")
    cli.add_argument("--timeout", type=int, default=900)
    args = cli.parse_args()
    if (not (args.app / "bin" / "MxMotion.exe").is_file() or args.timeout <= 0
            or args.launcher and not (args.app / "MotionLauncher.exe").is_file()):
        cli.error("请检查主版运行目录、启动方式和超时设置")
    if args.output.exists() and (not args.output.is_dir() or any(args.output.iterdir())):
        cli.error("输出位置须为空目录或新的目录")
    inputs = {"model": args.model, "reference": args.reference}
    if args.release_log:
        inputs["releases"] = args.release_log
    types = {"model": {".acf", ".adm", ".cmd"}, "reference": {".req", ".csv"}, "releases": {".msg"}}
    for key, path in inputs.items():
        if path.is_symlink() or not path.is_file() or path.suffix.lower() not in types[key]:
            cli.error(f"输入文件或扩展名不正确  {path}")
    before = {k: digest(p) for k, p in inputs.items()}
    extra = ["--migration-trial", "--migration-no-ui", "--migration-replay", str(args.model.resolve()),
             "--migration-reference", str(args.reference.resolve())]
    if args.release_log:
        extra.extend(["--migration-releases", str(args.release_log.resolve())])
    if args.max_step is not None:
        if not math.isfinite(args.max_step) or args.max_step <= 1.e-12:
            cli.error("内部步长须为大于 1e-12 秒的有限值")
        extra.extend(["--migration-max-step", format(args.max_step, ".17g")])
    if args.zero_torque_limit is not None and not (math.isfinite(args.zero_torque_limit) and args.zero_torque_limit > 0):
        cli.error("近零矩最大绝对差须为正的有限值")
    from run_measurement_trial import run
    code = run(args.app.resolve(), args.output.resolve(), extra, args.timeout, launcher=args.launcher)
    if before != {k: digest(p) for k, p in inputs.items()}:
        raise SystemExit("复算期间输入已变更，请保留原件后另行核对")
    meta = args.output / "migration.json"
    if code or not meta.is_file():
        trace = args.output / "progress.txt"
        if trace.is_file():
            for row in trace.read_text(encoding="utf-8-sig").splitlines():
                if row.startswith("FAIL"):
                    print(row[:300])
        raise SystemExit("未完成复算，请检查输出目录的来源清单与求解记录")
    session = load(meta)
    if not session.get("replay") or not session["ok"]:
        raise SystemExit("此版本未完成独立工况复算")
    report = load(args.output / "comparison.json")
    if report["sha256"] != before["reference"]:
        raise SystemExit("参考文件与实际对照不一致")
    summary = judge(report, args.zero_torque_limit)
    summary.update(digests=before, localFrames=report["localFrames"], localStride=report["localStride"],
                   maxStep=args.max_step, zeroTorqueLimit=args.zero_torque_limit, start=report["start"], end=report["end"])
    if args.release_log:
        balanced = load(args.output / "balanced.json")
        if balanced["sha256"] != before["reference"] or balanced["frames"] != report["frames"]:
            raise SystemExit("按日志对照的参考文件或时刻数量不一致")
        summary["releaseBalance"] = judge(balanced, args.zero_torque_limit)
    result = args.output / "assessment.json"
    with result.open("x", encoding="utf-8") as stream:
        json.dump(summary, stream, indent=2, ensure_ascii=False, allow_nan=False)
    print(f"{report['localFrames']} 帧，核对 {report['frames']} 个原始时刻、{len(report['groups'])} 列")
    for issue in summary["issues"]:
        print(issue)
    print(f"原分量动力学指标{'通过' if summary['ok'] else '需复核'}　{result}")
    if args.strict and not summary["ok"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
