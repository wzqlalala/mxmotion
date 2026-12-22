# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""只读检查主版功能清单，或根据上次同步的记录安全更新 Markdown 和 Excel。"""

import argparse
import hashlib
import json
import os
import posixpath
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from collections import Counter
from datetime import date, datetime
from io import BytesIO
from pathlib import Path
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"
MD = DOCS / "MxSim_Motion_功能列表.md"
BOOK = MD.with_suffix(".xlsx")
STATUS = ["已开放", "有条件", "已规划", "开发中", "待验收", "未规划", "未启用"]
LIVE = set(STATUS[:2])
PLANNED = set(STATUS[2:5])
PRIORITY = ["待定", "高", "中", "低"]
DETAIL = ["功能编码", "一级模块", "二级功能", "三级功能", "状态", "功能说明", "操作入口",
          "适用条件与边界", "手册依据", "需求来源", "优先级", "目标版本", "验收要点"]
MD_HEADER = [DETAIL[0], *DETAIL[2:]]
SHEETS = ["模块总览", "功能明细"]
STAMP = "MotionFeatures-v2"
SECTION = re.compile(r'(?m)^<a id="mod-([a-z][a-z0-9]{1,6})"></a>\n## (.+)\n\n(.+)\n')
TABLE = re.compile(r"(?m)(?:^\|[^\n]+\|\n)+")
DATE = re.compile(r"\*\*适用版本\*\*\s*(.+?)\s+\*\*核对日期\*\*\s*(\d{4}-\d{2}-\d{2})")


def require(truth, message):
    if not truth:
        raise ValueError(message)


def read(file):
    return file.read_text(encoding="utf-8-sig")


def fingerprint(data):
    return hashlib.sha256(json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode()).hexdigest()


def replace_block(text, tag, lines):
    start, end = (f"<!-- {tag}:{side} -->" for side in ("start", "end"))
    require(text.count(start) == text.count(end) == 1 and text.index(start) < text.index(end),
            f"请保留 {tag} 的一对生成标记")
    return text.split(start)[0] + "\n".join([start, *lines, end]) + text.split(end)[1]


def encode_cell(text):
    return (text.replace("&", "&amp;").replace("|", "&#124;").replace("<", "&lt;")
            .replace(">", "&gt;").replace("\n", "<br>"))


def decode_cell(text):
    return (text.strip().replace("<br>", "\n").replace("&lt;", "<").replace("&gt;", ">")
            .replace("&#124;", "|").replace("&amp;", "&"))


def md_row(values):
    return "| " + " | ".join(encode_cell(v) for v in values) + " |"


def check_rows(rows, modules, locations):
    codes, labels = set(), set()
    valid = {m[1] for m in modules}
    for row, loc in zip(rows, locations, strict=True):
        key, module, group, name, state, desc, route, limit, manual, source, priority, version, goal = row
        here = f"{loc} {key}"
        require(re.fullmatch(r"[A-Z][A-Z0-9]{1,6}-\d{3,}", key), f"{here} 的编码格式有误")
        require(key not in codes, f"{here} 编码重复。新增时请留空 A 列。")
        require(module in valid, f"{here} 一级模块无效「{module}」，请从下拉列表中选择")
        for field in (2, 3, 4, 5):
            require(row[field] not in ("", "—"), f"{here} 缺少{DETAIL[field]}")
        require((module, group, name) not in labels, f"{here} 功能重复「{group} / {name}」")
        require(state in STATUS, f"{here} 状态无效「{state}」")
        require(not priority or priority in PRIORITY, f"{here} 优先级无效「{priority}」")
        require(not manual or re.fullmatch(r"(操作|设计) \d+(?:\.\d+)+", manual),
                f"{here} 手册依据应写为“操作 5.11”或“设计 10.7”等节号，无依据可留空")
        if state in LIVE:
            require(route not in ("", "—") and manual, f"{here} 已可用的功能需填写操作入口和手册依据")
        if state == "有条件":
            require(limit not in ("", "—"), f"{here} 请注明适用条件与边界")
        codes.add(key)
        labels.add((module, group, name))


def read_tables(doc):
    sections = list(SECTION.finditer(doc))
    modules, rows, locations = [], [], []
    for i, match in enumerate(sections):
        prefix, name, purpose = match.groups()
        code = prefix.upper()
        require(all(x[0] != code and x[1] != name for x in modules), f"重复模块 {name}")
        modules.append([code, name, purpose.removesuffix("。")])
        end = sections[i + 1].start() if i + 1 < len(sections) else len(doc)
        tables = TABLE.findall(doc, match.end(), end)
        require(len(tables) == 1, f"{name} 需要且只能有一张连续的功能明细表")
        table = [[decode_cell(c) for c in line[1:-1].split("|")] for line in tables[0].splitlines()]
        require(len(table) >= 2 and table[0] == MD_HEADER, f"{name} 表头已变更")
        for row in table[2:]:
            require(len(row) == len(MD_HEADER), f"{name} 列数错误。单元格内竖线请使用 &#124;。{row[:3]}")
            row[7] = row[7].removeprefix("[").removesuffix("]")
            rows.append([row[0], name, *row[1:]])
            locations.append("Markdown " + name)
    require(rows, "未找到功能明细")
    check_rows(rows, modules, locations)
    return modules, rows


def write_modules(doc, modules, rows):
    """保留正文、标题和说明，只重写各模块的明细区域。"""
    sections = list(SECTION.finditer(doc))
    for i in reversed(range(len(sections))):
        end = sections[i+1].start() if i+1 < len(sections) else len(doc)
        table = TABLE.search(doc, sections[i].end(), end)
        lines = [md_row(MD_HEADER), md_row(["---"] * len(MD_HEADER))]
        for item in rows:
            if item[1] == modules[i][1]:
                row = [item[0], *item[2:]]
                row[7] = f"[{item[8]}]" if item[8] else ""
                lines.append(md_row(row))
        doc = doc[:table.start()] + "\n".join(lines) + "\n" + doc[table.end():]
    return doc


def manual_index(modules, references):
    """若小节没有专用锚点则链接最近的上级章，仍显示精确节号。"""
    links, versions = [], []
    for kind in ("操作", "设计"):
        file = f"MxSim_Motion_{kind}手册.md"
        text = read(DOCS / file)
        if kind == "操作":
            matrix = text.split("### 16.1 ")[1].split("### 16.2 ")[0]
            expected = set(re.findall(r"(?m)^\| \d+ \| ([^|]+?) \|", matrix))
            actual = {m[1] for m in modules}
            require(expected == actual, f"与操作手册功能对照表的模块差异 {sorted(expected ^ actual)}")
            versions.append(re.findall(r"(?m)^\| (V\d+\.\d+) \|", text)[-1])
        else:
            versions.append(re.search(r"文档修订\s*(V\d+\.\d+)", text)[1])
        headings = {}
        heading = r'^(?:<a id="([^"]+)"></a>\s*)?#{2,5} (\d+(?:\.\d+)*)\.?\s'
        for anchor, number in re.findall(heading, text, re.M):
            parent = number.rpartition(".")[0]
            headings[number] = anchor or headings.get(parent, "")
        for label in sorted(ref for ref in references if ref.startswith(kind)):
            no = label.split()[1]
            require(headings.get(no), f"未找到章节或锚点 {label}")
            links.append(f"[{label}]: {file}#{headings[no]}")
    version = ("操作与设计手册 " + versions[0] if versions[0] == versions[1]
               else f"操作手册 {versions[0]}、设计手册 {versions[1]}")
    return links, version


def ribbon_commands():
    """核对静态注册的命令。下拉项、右键和其他动态入口还需要人工核对。"""
    src = ROOT / "GUI/src"
    motion = src / "Extensions/Motion"

    def cpp(path):
        return re.sub(r"//[^\n]*|/\*[\s\S]*?\*/", "", read(path))

    plugin = cpp(motion / "MotionExtensionPlugin.cpp")
    # 主版有直接注册、整组规划和专属工具三种入口，线缆页另有命令表。
    plugin = re.sub(r'QStringLiteral\("([^"]+)"\)', r'"\1"', plugin)
    active, planned = set(), set()
    tab = "主页"
    for line in plugin.splitlines():
        page = re.search(r'\b(?:createRibbonPage|addGroup)\(\s*"([^"]+)"', line)
        if page:
            tab = page[1]
        btn = re.search(r'\b(addPlannedBtn|addBtn|airButton)\(\s*\w+,\s*"([^"]+)"', line)
        if btn:
            (planned if btn[1] == "addPlannedBtn" else active).add((tab, btn[2].rstrip("…")))
        cmd = re.search(r'^\s*command\(\s*"([^"]+)",', line)
        if cmd:
            active.add((tab, cmd[1]))
    active.update(re.findall(r'advancedTool\("([^"]+)",\s*"([^"]+)"', plugin))
    for page, group in re.findall(r'addPlannedGroup\("([^"]+)",[^{;]*\{([^}]+)\}', plugin):
        planned.update((page, name) for name in re.findall(r'"([^"]+)"', group))
    cable = cpp(motion / "UI/MotionCableRibbon.h")
    active.update(("线缆", n) for n in re.findall(r'\{A::\w+,\s*"[^"]+",\s*"([^"]+)"', cable))
    menu = cpp(src / "MainWindow/mMenuWidget.cpp")
    for method in ("initGeometry", "initGeometrySketch"):
        part = menu.split(f"void mMenuWidget::{method}()")[1].split("void mMenuWidget::")[0]
        active.update(("几何", s) for s in re.findall(r'(?:\{\s*|addToolBtn\(|setQToolButton\(\w+,\s*)"([^"]+)",\s*":/', part))
    require(active and planned and any(k == "线缆" for k, _ in active), "未提取到功能区命令，请检查注册方式")
    return active, planned


def check_ribbon(features):
    active, planned = ribbon_commands()
    found_active, found_plan = set(), set()
    # 共用页面还有主窗口提供的分组和动态命令。专属页的一级命令则双向检查。
    pages = {x[1] for x in features} - {"主页", "几何", "显示", "选择"}
    for item in features:
        state = item[4]
        if state not in LIVE | PLANNED:
            continue
        expected, found = (active, found_active) if state in LIVE else (planned, found_plan)
        for path in item[6].split(" / "):
            module, *parts = path.split(" › ")
            if module in pages and parts:
                for name in parts[0].split("、"):
                    require((module, name) in expected, f"{item[0]} 的入口已变更或状态有误 {path}")
            for group in parts:
                found.update((module, name.strip()) for name in group.split("、"))
    for label, commands, found in (("已注册", active, found_active), ("已规划", planned, found_plan)):
        missing = sorted(commands - found)
        require(not missing, f"{label}入口缺失或状态不符 {missing}")
    return len(active), len(planned)


def assemble(doc):
    modules, rows = read_tables(doc)
    active, planned = check_ribbon(rows)
    links, version = manual_index(modules, {r[8] for r in rows if r[8]})
    meta = DATE.search(doc)
    require(meta, "缺少适用版本或核对日期")
    product, checked = meta.groups()
    date.fromisoformat(checked)
    info = f"{product}    核对日期 {checked}    {version}"
    notes = re.findall(r"(?m)^- \*\*(\w+)\*\*\s+(.+)$", doc.split("<!-- summary:start -->")[0])
    require([n[0] for n in notes] == STATUS, "需按顺序说明各状态的含义")
    overview = [["一级模块", *STATUS, "合计", "主要用途"]]
    nav = [md_row(overview[0]), md_row(["---", *(["---:"] * (len(STATUS)+1)), "---"])]
    for code, module, purpose in modules + [["", "总计", ""]]:
        counts = Counter(x[4] for x in rows if not code or x[1] == module)
        nums = [counts[s] for s in STATUS] + [sum(counts.values())]
        overview.append([module, *nums, purpose])
        label = f"[{module}](#mod-{code.lower()})" if code else f"**{module}**"
        nav.append(md_row([label, *map(str, nums), purpose or "—"]))
    summary = (f"对照{version}。共 {len(rows)} 条记录，其中已开放 {counts['已开放']} 项、"
               f"有条件 {counts['有条件']} 项。**未规划 {counts['未规划']} 项**，仅供评估。")
    new = replace_block(replace_block(doc, "summary", [summary, "", *nav]), "references", links)
    data = dict(overview=overview, info=info, notes=notes, features=[DETAIL, *rows], priorities=PRIORITY,
                stamp=[STAMP, fingerprint(new), fingerprint(sorted(rows))])
    print(f"{len(modules)} 个模块，{len(rows)} 个条目。" + "，".join(f"{s} {counts[s]}" for s in STATUS))
    print(f"已对照 {active} 个注册入口、{planned} 个规划入口及 {len(links)} 处手册引用。")
    return new, data


def book_content(book):
    """只读解析用户保存的工作簿。接受共享文本、内联文本、重新排序及表尾新增行。"""
    with ZipFile(book) as z:
        def xml(name):
            return ET.fromstring(z.read(name))

        def string(node):
            return "".join(t.text or "" for t in node.findall(".//{*}t"))

        strings = [string(x) for x in xml("xl/sharedStrings.xml")] if "xl/sharedStrings.xml" in z.namelist() else []
        tabs = xml("xl/workbook.xml").findall(".//{*}sheet")
        names = [x.get("name") for x in tabs]
        require(names[:2] == SHEETS and len(names) in (2, 3), "请保留原有的模块总览、功能明细工作表和顺序")
        targets = {r.get("Id"): posixpath.normpath(posixpath.join("xl", r.get("Target"))).lstrip("/")
                   for r in xml("xl/_rels/workbook.xml.rels")}
        pages = []
        for tab in tabs[:2]:
            rid = next(v for k, v in tab.attrib.items() if k.endswith("}id"))
            pages.append(xml(targets[rid]))

        def cells(page, detail):
            grid, formulas = {}, {}
            for cell in page.iterfind(".//{*}c"):
                addr = cell.get("r")
                val = cell.findtext("{*}v", "")
                kind = cell.get("t")
                require(kind != "e", f"{'功能明细' if detail else '模块总览'} {addr} 公式报错 {val}")
                if cell.find("{*}f") is not None:
                    require(not detail, f"功能明细 {addr} 请粘贴为文本或值，不支持公式")
                    formulas[addr] = cell.findtext("{*}f", "")
                if kind == "s":
                    val = strings[int(val)]
                elif kind == "inlineStr":
                    val = string(cell)
                if val:
                    grid[addr] = val.replace("\r\n", "\n").strip()
            return grid, formulas

        summary, formulas = cells(pages[0], False)
        detail, _ = cells(pages[1], True)
        legacy = len(names) == 3
        header = DETAIL[:9] if legacy else DETAIL
        cols = "ABCDEFGHIJKLM"[:len(header)]
        require([detail.get(col + "1") for col in cols] == header, "功能明细表头已变更，请保留原表头和列顺序")
        require(all(re.fullmatch(f"[{cols}]\\d+", cell) for cell in detail), "明细表右侧有额外数据，请先另存保留")
        row_numbers = sorted({int(addr[1:]) for addr in detail} - {1})
        items = [(n, [detail.get(f"{c}{n}", "") for c in cols]) for n in row_numbers]
        marker = next((k[1:] for k, v in summary.items() if v == STAMP and k.startswith("B")), "")
        stamp = [summary.get(c + marker, "") for c in "BCD"]
        require(legacy or (stamp[0] == STAMP and all(re.fullmatch("[a-f0-9]{64}", k) for k in stamp[1:])),
                "工作簿中没有完整的同步记录。请先另存改动并恢复上次同步版本。")
        auto = []
        for path in z.namelist():
            if re.fullmatch(r"xl/tables/table\d+\.xml", path):
                auto.extend(node.get("ref", "") for node in xml(path).findall("{*}autoFilter"))
        lists = {node.get("sqref"): (node.findtext("{*}formula1", "") or "").strip('"').split(",")
                 for node in pages[1].iterfind(".//{*}dataValidation") if node.get("type") == "list"}
        return dict(items=items, summary=summary, formulas=formulas, stamp=stamp,
                    filters=auto, choices=lists, legacy=legacy)


def verify_workbook(content, data):
    """检查总览公式缓存、状态下拉框、筛选范围以及全部明细。"""
    require(not content["legacy"] and content["stamp"] == data["stamp"], "版本记录不一致，请运行 --sync")
    items = content["items"]
    require(sorted(row for _, row in items) == sorted(data["features"][1:]), "Excel 明细有变更，请运行 --sync")
    grid, overview = content["summary"], data["overview"]
    require(grid.get("B3") == data["info"], "总览版本或核对日期过期")
    for addr, label in zip(("B4", "C4", "D4"), ("新增功能", "批量新增", "查改明细"), strict=True):
        require(grid.get(addr) == label and "HYPERLINK(" in content["formulas"].get(addr, "").upper(),
                f"模块总览 {addr} 缺少{label}链接")
    for j, pair in enumerate(data["notes"], start=len(overview) + 7):
        require([grid.get(f"{c}{j}") for c in "BC"] == list(pair), "总览状态说明过期")
    for n, row in enumerate(overview, 5):
        for col, value in enumerate(row, 1):
            addr = f"{chr(65 + col)}{n}"
            actual = grid.get(addr, "")
            if isinstance(value, int):
                require(addr in content["formulas"], f"模块总览 {addr} 缺少公式")
                ok = actual in (str(value), f"{value}.0")
            else:
                ok = actual == value
            require(ok, f"模块总览 {addr} 应为 {value!r}，实际 {actual!r}。请运行 --sync 刷新")
    end = max(n for n, _ in items)
    ranges = content["filters"]
    require(len(ranges) == 1 and re.fullmatch(r"A1:M\d+", ranges[0]) and int(ranges[0][4:]) >= end,
            "明细表筛选范围不完整")
    for col, values in [("B", [r[0] for r in overview[1:-1]]), ("E", STATUS), ("K", PRIORITY)]:
        require(any(re.fullmatch(fr"{col}2:{col}\d+", ref) and int(ref[4:]) >= end and opts == values
                    for ref, opts in content["choices"].items()), f"{col} 列下拉选择范围或选项错误")


def check_legacy(content, rows):
    """只允许无歧义的旧版升级。未规划条目和跟踪列在旧版不存在。"""
    expected = []
    for item in rows:
        if item[4] == "未规划":
            continue
        old = item[:9]
        if old[4] in {"已规划", "未启用"}:
            old[4] = "未开放"
        expected.append(old)
    require(sorted(expected) == sorted(row for _, row in content["items"]),
            "旧表与原清单的明细不一致，请先将差异合并到清单，保留原表后再升级。")


def sync_document(doc, content, write_only):
    modules, rows = read_tables(doc)
    if content["legacy"]:
        check_legacy(content, rows)
        return doc
    current = {r[0]: r for r in rows}
    items = content["items"]
    _, base_doc, base_rows = content["stamp"]
    changed = fingerprint(sorted(row for _, row in items)) != base_rows
    if not changed:
        missing = {row[0] for _, row in items} - current.keys()
        require(not missing, f"Markdown 缺少原条目 {sorted(missing)}，请恢复原编码。停用请保留原行并更新状态。")
        return doc
    require(fingerprint(doc) == base_doc,
            "Markdown 和 Excel 都有改动，已停止。请另存一份 Excel，将两端改动合并到一端，"
            "另一端恢复到上次同步的内容，再运行 --sync。")
    require(not write_only, "Excel 有未同步的修改，不能用 --write 覆盖。请关闭表格后运行 --sync。")
    prefixes = {name: code for code, name, _ in modules}
    maximum = Counter()
    for key in current:
        prefix, number = key.split("-")
        maximum[prefix] = max(maximum[prefix], int(number))

    imported, locations, additions = [], [], []
    for n, values in items:
        row = values.copy()
        loc = f"功能明细第 {n} 行"
        if row[0]:
            require(row[0] in current, f"{loc} 编码不在原表中。新增请留空 A 列，修改请保留原编码。")
        else:
            require(row[1] in prefixes, f"{loc} 请在 B 列选择一级模块")
            prefix = prefixes[row[1]]
            maximum[prefix] += 1
            row[0] = f"{prefix}-{maximum[prefix]:03d}"
            row[4] = row[4] or "未规划"
            additions.append(row[0])
        row[8] = row[8].removeprefix("[").removesuffix("]")
        if row[8] == "—":
            row[8] = ""
        imported.append(row)
        locations.append(loc)
    check_rows(imported, modules, locations)
    # 如涉及新引用，错误信息要能回到用户修改的表格行。
    refs = {r[8] for r in imported if r[8]} - {r[8] for r in rows if r[8]}
    for ref in sorted(refs):
        try:
            manual_index(modules, {ref})
        except ValueError as error:
            loc = next(p for p, r in zip(locations, imported, strict=True) if r[8] == ref)
            raise ValueError(f"{loc} 手册依据有误。{error}") from error
    by_id = {r[0]: r for r in imported}
    missing = current.keys() - by_id.keys()
    require(not missing, f"Excel 缺少原条目 {sorted(missing)}，请恢复原行和编码。停用可改状态。")
    changes = sum(row != by_id[key] for key, row in current.items())
    print(f"从 Excel 读取新增 {len(additions)} 条、修改 {changes} 条。" + "、".join(additions))
    ordered = [by_id[key] for key in (*current, *additions)]
    new = write_modules(doc, modules, ordered)
    require(sorted(read_tables(new)[1]) == sorted(imported), "部分单元格转成 Markdown 后发生变化，请检查特殊字符")
    return DATE.sub(lambda match: match[0][:-10] + date.today().isoformat(), new, count=1)


def save(new, data, original_md, original_book):
    """同卷生成并回读校验。写入前复查编辑冲突，保留上次的两份原件。"""
    tool = Path(__file__).with_name("build_motion_features.mjs")
    bundled = Path.home() / ".cache/codex-runtimes/codex-primary-runtime/dependencies/node/bin/node.exe"
    node = os.environ.get("NODE") or (str(bundled) if bundled.is_file() else shutil.which("node"))
    require(node, "未找到 Node.js，无法生成 Excel，原文件未改动。")
    with tempfile.TemporaryDirectory(dir=DOCS) as tmp:
        target, draft = Path(tmp) / BOOK.name, Path(tmp) / MD.name
        draft.write_text(new, encoding="utf-8", newline="\n")
        print("正在生成并复核工作簿…", flush=True)
        run = subprocess.run([node, str(tool), str(target)], input=json.dumps(data, ensure_ascii=False).encode(),
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if run.returncode:
            message = run.stdout.decode("utf-8", errors="replace")
            if "Cannot find module '@oai/artifact-tool'" in message:
                message = "当前 Node.js 环境缺少 @oai/artifact-tool。"
            raise ValueError("工作簿生成失败，未覆盖原件。\n" + message[-1200:])
        verify_workbook(book_content(target), data)
        require(MD.read_bytes() == original_md and (BOOK.read_bytes() if BOOK.exists() else None) == original_book,
                "生成期间有其他人保存了文件，已停止替换，请重新核对后运行。")
        history = ROOT / ".local/feature-list-history" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
        history.mkdir(parents=True)
        (history / MD.name).write_bytes(original_md)
        if original_book is not None:
            (history / BOOK.name).write_bytes(original_book)
        # 先替换最可能因 Excel 占用而失败的文件。第二步失败时恢复工作簿。
        try:
            target.replace(BOOK)
        except PermissionError as error:
            raise ValueError("表格被占用，请保存并关闭 Excel 后重试。原清单未改动。") from error
        try:
            require(MD.read_bytes() == original_md, "Markdown 在同步期间发生变化，请重试")
            if new != read(MD):
                draft.replace(MD)
        except (OSError, ValueError):
            if original_book is not None:
                target.write_bytes(original_book)
                target.replace(BOOK)
            else:
                BOOK.replace(target)
            raise
        print("同步前副本已保存在 " + str(history.relative_to(ROOT)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="只读核对清单、程序入口、手册与 Excel（默认）")
    mode.add_argument("--sync", action="store_true", help="自动判断编辑方向，同步明细并更新导航、引用和统计")
    mode.add_argument("--write", action="store_true", help="从 Markdown 重建表格，保护 Excel 未同步的改动")
    args = parser.parse_args()
    original_md = MD.read_bytes()
    source = original_md.decode("utf-8-sig").replace("\r\n", "\n")
    original_book = BOOK.read_bytes() if BOOK.is_file() else None
    content = book_content(BytesIO(original_book)) if original_book is not None else None
    updating = args.sync or args.write
    doc = sync_document(source, content, args.write) if updating and content else source
    new, data = assemble(doc)
    if not updating:
        require(content, f"缺少 {BOOK.name}，请运行 --sync")
        require(doc == new, "模块导航或手册引用未同步，请运行 --sync")
        verify_workbook(content, data)
    elif args.sync and content and source == new and content["stamp"] == data["stamp"]:
        try:
            verify_workbook(content, data)
            print("两份清单已同步，无需重写。")
        except ValueError:
            save(new, data, original_md, original_book)
    else:
        save(new, data, original_md, original_book)
    print("Markdown、Excel 与当前资料核对通过。")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, BadZipFile, ET.ParseError, KeyError, IndexError) as error:
        sys.exit(f"功能列表校验失败。{error}")
