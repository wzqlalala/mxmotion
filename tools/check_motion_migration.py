"""清点源记录，复核迁移报告。只读文件，不执行外部模型的任何命令。"""
import argparse
import collections
import hashlib
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RECORD = re.compile(r"^([A-Za-z][A-Za-z_0-9]*)\s*/")
REQUEST = re.compile(r"(?:^|[,\\])\s*F([1-8])\s*=", re.I)


def records(text, command):
    pending = ""
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("!"):
            continue
        if command:
            pending = (pending + " " + line.rstrip("&")).strip()
            if not line.endswith("&"):
                yield pending
                pending = ""
        elif line.startswith((",", "\\")):
            pending += line
        else:
            if pending:
                yield pending
            pending = line
    if pending:
        yield pending


def inventory(path):
    content = path.read_bytes().decode("utf-8-sig", "replace")
    counts = collections.Counter()
    components = 0
    for row in records(content, path.suffix.lower() == ".cmd"):
        if path.suffix.lower() == ".cmd":
            counts[re.split(r"\s+\w+\s*=", row, maxsplit=1)[0].strip().lower()[:100]] += 1
        elif row.upper().startswith("ADAMS/VIEW"):
            continue
        elif row.upper() == "END":
            counts["END"] += 1
        elif match := RECORD.match(row):
            key = match[1].upper()
            counts[key] += 1
            if key == "REQUEST":
                components += len(REQUEST.findall(row))
    return counts, components


def check_packages(directory, summary, expected, source):
    """复验工作台和命令行共用的逐项目录，首份报告不能代替整批。"""
    state = dict(summary.get("batch") or {})
    folder = state.pop("directory", "")
    base = (directory / folder).resolve()
    if not folder or base.parent != directory.resolve():
        raise SystemExit("批量结果目录异常")
    if (not (base / "summary.csv").is_file()
            or json.loads((base / "summary.json").read_text(encoding="utf-8-sig")) != state
            or state["canceled"] or state["exportModels"] or state["failed"]):
        raise SystemExit("批量汇总缺失、状态不符或处理未完成")
    entries = {e["source"]: e for e in state["entries"]}
    if (set(entries) != set(expected) or len(entries) != len(state["entries"])
            or len(entries) != state["total"] or state["processed"] != len(entries)
            or len(entries) != len(summary["files"])):
        raise SystemExit("批量结果与源文件目录不一致")
    checked = set()
    folders = set()
    ready = 0
    for report in summary["files"]:
        key = report["source"]
        if key not in entries or key in checked:
            raise SystemExit(f"批量报告重复或未知 {key}")
        checked.add(key)
        row = entries[key]
        path = (base / row["directory"]).resolve()
        if path.parent != base or path in folders or row["project"] or any(path.glob("*.motion.json")):
            raise SystemExit(f"预检写入了模型或目录冲突 {key}")
        folders.add(path)
        saved = json.loads((path / "report.json").read_text(encoding="utf-8-sig"))
        if (saved != {k: v for k, v in report.items() if k != "source"} or not (path / "report.csv").is_file()
                or saved["calculated"] or saved["assisted"] or row["ready"] != report["importable"]):
            raise SystemExit(f"批量结论和单文件检查不一致 {key}")
        if saved["files"]:
            with (source / key).open("rb") as handle:
                digest = hashlib.sha256()
                for chunk in iter(lambda: handle.read(1024 * 1024), b""):
                    digest.update(chunk)
            if saved["files"][0]["sha256"] != digest.hexdigest():
                raise SystemExit(f"来源内容已变更 {key}")
        if row["ready"]:
            ready += 1
        else:
            print(f"需处理  {key}  {row.get('note', '')[:110]}")
    if ready != state["ready"] or ready + state["blocked"] != len(entries):
        raise SystemExit("批次汇总数字不一致")
    print(f"目录预检{state['status']}。共 {len(entries)} 份，可导入 {ready} 份，"
          f"其中有差异 {state['withDifferences']} 份，需处理 {state['blocked']} 份。未执行模型。")
    return state["blocked"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, help="另选输入样本目录")
    parser.add_argument("--strict-comparison", action="store_true", help="要求已做数值对照的项目全部达标")
    parser.add_argument("--evidence", type=Path, help="检查工作台生成的批次结果")
    parser.add_argument("--app", type=Path, help="在此主版目录的独立桌面上运行回归")
    parser.add_argument("--timeout", type=int, default=300)
    parser.add_argument("--require-importable", action="store_true", help="目录预检遇到不能导入的文件返回非零")
    parser.add_argument("--preview", action="store_true", help="仅检查并生成逐文件报告，不运行模型")
    parser.add_argument("--launcher", action="store_true", help="通过随包启动器执行隔离桌面实测")
    parser.add_argument("--no-ui", action="store_true", help="跳过工作台测试，仅验证读取和计算")
    parser.add_argument("--winch-benchmark", action="store_true", help="复核双端卷扬五组源结果和功率")
    parser.add_argument("--trial-models", type=Path, help="逐一重开并复算随包的原生模型，兼容首批七组")
    parser.add_argument("--assembly-check", type=Path, help="在独立桌面上按指定的部件与 STEP 文件表试算装配体")
    parser.add_argument("--trusted-database", type=Path, help="仅限自建的四连杆或起升台架，本机源程序将在副本上运行")
    parser.add_argument("--trusted-discrete", type=Path, help="仅限自建离散绳台架，允许按确认后的参数调用本机程序")
    parser.add_argument("--segments", type=int, choices=[15, 60], help="自建台架预期的段数")
    parser.add_argument("--trusted-digest", help="运行前确认的自建文件 SHA-256")
    parser.add_argument("--source-release", help="明确使用的本机源程序版本")
    parser.add_argument("--generated-model", choices=["linkage", "hoist"], help="自建原库模型名称")
    args = parser.parse_args()
    if args.require_importable and not (args.preview and args.evidence):
        parser.error("完整导入检查需要 --preview 及 --evidence")
    if any((args.trusted_database, args.trusted_discrete, args.trusted_digest, args.source_release,
            args.generated_model, args.segments)):
        source_input = args.trusted_database or args.trusted_discrete
        if (not args.app or args.no_ui or args.preview or not args.source_release or not args.trusted_digest
                or not source_input or not source_input.is_file() or source_input.is_symlink()
                or bool(args.trusted_database) == bool(args.trusted_discrete)):
            parser.error("辅助回归需单独指定主程序、可信自建文件、摘要和源版本，且必须运行界面")
        if args.trusted_database:
            if not args.generated_model or args.segments or source_input.suffix.lower() != ".bin":
                parser.error("原库辅助回归需指定自建库名称")
        elif (args.generated_model or not args.segments or args.source_release != "2024.1"
              or source_input.suffix.lower() != ".cmd"):
            parser.error("离散绳辅助回归需指定自建台架的预期段数和已核实的 2024.1 版")
        import hashlib
        digest = hashlib.sha256()
        with source_input.open("rb") as original:
            for chunk in iter(lambda: original.read(1024 * 1024), b""):
                digest.update(chunk)
        if digest.hexdigest() != args.trusted_digest.lower():
            parser.error("摘要不一致，不允许启动源程序")
    if args.winch_benchmark and (args.preview or not args.evidence):
        parser.error("卷扬复算需要新的输出目录或既有专项复算结果")
    if args.launcher and (not args.app or not (args.app / "MotionLauncher.exe").is_file()):
        parser.error("需指定包含启动器的主程序目录")
    if args.trial_models and (not args.app or args.no_ui or args.preview or not args.trial_models.is_dir()):
        parser.error("试用模型重开需要指定目录、主程序及工作台测试")
    if args.assembly_check and (not args.app or args.no_ui or args.preview or not args.assembly_check.is_file()):
        parser.error("装配体试算需要关联表、主程序以及工作台测试")
    source = args.source or ROOT / "motionengine/data/testing"
    if not source.is_dir():
        parser.error(f"找不到输入目录 {source}")
    if args.app:
        if not args.evidence or (args.evidence.is_dir() and any(args.evidence.iterdir())):
            parser.error("请通过 --evidence 指定新的空目录，避免混用历史结果")
        from run_measurement_trial import run
        extra = ["--migration-trial", "--migration-directory", str(source.resolve()),
                 "--migration-fixtures", str(ROOT / "specs/015-adams-model-migration/fixtures")]
        if args.preview:
            extra.append("--migration-preview")
        if args.winch_benchmark:
            extra.append("--migration-winch")
        if args.trial_models:
            extra.extend(["--migration-trial-models", str(args.trial_models.resolve())])
        if args.assembly_check:
            extra.extend(["--migration-assembly", str(args.assembly_check.resolve())])
        if args.trusted_discrete:
            extra.extend(["--migration-trusted-discrete", str(args.trusted_discrete.resolve()),
                          "--migration-segments", str(args.segments),
                          "--migration-trusted-digest", args.trusted_digest.lower(),
                          "--migration-source-release", args.source_release])
        if args.trusted_database:
            extra.extend(["--migration-trusted-database", str(args.trusted_database.resolve()),
                          "--migration-trusted-digest", args.trusted_digest.lower(),
                          "--migration-generated-model", args.generated_model,
                          "--migration-source-release", args.source_release])
        if not args.preview:
            extra.extend(["--migration-modal-source", str(ROOT / "motionengine/data/testing/physics/fourbar_coupler.mnf")])
        if args.no_ui:
            extra.append("--migration-no-ui")
        code = run(args.app.resolve(), args.evidence.resolve(), extra, args.timeout, launcher=args.launcher)
        if code:
            progress = args.evidence / "progress.txt"
            if progress.is_file():
                for line in progress.read_text(encoding="utf-8-sig").splitlines():
                    if line.startswith("FAIL"):
                        print(line[:250])
            raise SystemExit(code)
    paths = sorted(p for p in source.rglob("*") if p.suffix.lower() in {".adm", ".cmd", ".acf", ".bin"}
                   and p.is_file() and not p.is_symlink() and p.resolve().is_relative_to(source.resolve()))
    if not paths:
        raise SystemExit("没有输入文件")
    total = collections.Counter()
    expected = {}
    explicit_components = 0
    for path in paths:
        if path.suffix.lower() == ".bin" or path.stat().st_size > 64 * 1024 * 1024:
            counts, components = collections.Counter(), 0
        elif args.preview and path.suffix.lower() == ".cmd":
            counts, components = collections.Counter({"CMD": sum(inventory(path)[0].values())}), 0
        else:
            counts, components = inventory(path)
        total.update(counts)
        expected[path.relative_to(source).as_posix()] = counts
        explicit_components += components
    result = {"files": len(paths), "records": total, "explicitRequestFields": explicit_components}
    print(json.dumps(result, ensure_ascii=False, sort_keys=True))
    if not args.source:
        baseline = (len(paths), sum(total.values()) - total["END"], total["REQUEST"], total["END"])
        if baseline != (20, 428, 102, 20):
            raise SystemExit(f"样本基线变化，需复核 {baseline}")
    if args.strict_comparison and (not args.evidence or args.preview):
        parser.error("数值对照需要实际复算的证据目录")
    if args.evidence:
        summary = json.loads((args.evidence / "migration.json").read_text(encoding="utf-8-sig"))
        if not summary["ok"] or not summary["files"]:
            raise SystemExit("迁移验证未通过或无输入")
        if bool(summary.get("previewOnly")) != args.preview:
            raise SystemExit("只读报告与数值回归的验证模式不符")
        blocked = check_packages(args.evidence, summary, expected, source) if args.preview else 0
        for item in summary["checks"]:
            if not item["ok"]:
                raise SystemExit(f"未通过 {item['name']}")
        for diff in summary.get("differences", []):
            if "maxDeviation" in diff:
                print(f"对照超差 {diff['model']} {diff['name']}  {diff['maxDeviation']:.7g} {diff['unit']}  "
                      f"目标低于 {diff['threshold']:.7g} {diff['unit']}  {diff['report']}")
            else:
                print(f"对照超差 {diff['model']} {diff['name']}  {diff['relativeRms']:.5%}  "
                      f"目标低于 {diff['threshold']:.3%}  {diff['report']}")
        if args.strict_comparison and ("differences" not in summary or summary["differences"]):
            raise SystemExit("未完成数值对照或有超差项")
        if args.winch_benchmark:
            benchmark = json.loads((args.evidence / "winch-reference.json").read_text(encoding="utf-8-sig"))
            expected_tests = {"winchStart", "winchEnd", "winchBoth", "winchCycle", "winchQuintic"}
            if len(benchmark) != 5 or {row["test"] for row in benchmark} != expected_tests:
                raise SystemExit("缺少卷扬工况")
            for row in benchmark:
                if (row["samples"] != 1001 or row["frames"] != 40001 or len(row["metrics"]) != 9
                        or any(not (v["difference"] < v["limit"]) for v in row["metrics"])):
                    raise SystemExit(f"卷扬复算不完整或超差 {row['test']}")
            print("五组卷扬的时刻、运动、收放、张力与功率检查通过。")
        checked = set()
        for item in summary["files"]:
            key = item["source"]
            if key not in expected or not key.lower().endswith(".adm"):
                continue
            if key in checked:
                raise SystemExit(f"重复记录 {key}")
            if not args.preview and not item.get("trial", {}).get("ok"):
                raise SystemExit(f"缺少求解结果 {key}")
            counts = collections.Counter(v["type"] for v in item["records"] if v["type"] != "TITLE")
            if args.preview and not item["importable"] and counts != expected[key]:
                print(f"阻断项未完整展开  {key}")
                checked.add(key)
                continue
            if counts != expected[key] or any(not v["status"] for v in item["records"]):
                raise SystemExit(f"{key} 声明不一致或缺少处理状态 {counts} / {expected[key]}")
            checked.add(key)
        if checked != {k for k in expected if k.lower().endswith(".adm")}:
            raise SystemExit("缺少求解数据集记录")
        if not args.preview:
            print(f"逐项记录一致。已核对 {len(checked)} 份数据集。")
        if args.require_importable and blocked:
            raise SystemExit("存在不能导入的文件")


if __name__ == "__main__":
    main()
