#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""tdr_digest.py——消化工具：源 docx → 参数化规则模板文档（.rtdoc）+ 消化报告。

提炼期一次性工具（与宿主零耦合）。主流程（03-技术路线 §4.2，逐节落实）：
  ⓪ E6 前置校验（扩展名/试解包/占用探测，C2；REF-01/C15 占用探测放宽为
    读模式试开——共享可读即消化并追加编辑中提示，真不可读才阻断）——
    校验不过=可读原因+非 0 退出码+不产出任何文件；
  ① 资产提取（T-01 部件闭包：默认去向表+manifest 对账 30 部件全有去向）；
  ② 正文切块（body 顶层片段+域/书签配对栈并块，边界永不落在域/书签对内部，
    B1 并块优先级高于章边界与表格整表块；块内容=源 XML 字节原样）；
  ③ 跨 run 高亮归并（R-a 域硬边界：fldChar/instrText=硬边界，跨度拆域前/
    域结果[in_field_result=引擎托管]/域后子跨度——C3-01/H-01 修法）；
  ④ 占位扫描候选（hl_001… 编号+occurrence+建议键名，T-08/T-05；空括号占位
    专项建议 displacement_max；S5-4：SEQ 缓存子跨度自动标注"引擎托管"）；
  ⑤ 非高亮需处置字面报告（D-10/D-24 六项：死子节/空段图片位/措辞候选/
    静态枚举/VML 文本框/页眉页脚封面残留——C3-04 扩页眉页脚扫描）；
  ⑥ 域清单/书签清单（R5：38 fldChar/28 书签逐一登记；_GoBack 单列 H-11；
    PAGEREF _Toc 死条目登记"刷新自愈" H-10/C3-08）；
  ⑦ B6 跨章 REF 防御检测 + C-11 循环块 w:pict warn + S5-1 模板特性清单 warn；
  ⑧ 规则层候选草稿生成（六层结构，02 §2.2；人工确认检查单 D-18 把关语义）。

子命令：
  <src.docx> <out_dir> [--suggest <path>]        消化（默认；--suggest 显式指定
                                                 建议表伴生文件 T0a，缺省=源 docx
                                                 同目录同名 XXX.suggest.jsonc
                                                 自动发现，无伴生=内置表）
  verify_roundtrip <src.docx> <container>       提炼产物基准①比对（FR-31①）
  upgrade_container <src.docx> <old> <out_dir>  R11 重消化+新旧 rules diff

工程约束：python 3.7 兼容（typing.Dict/List/Tuple；open 显式 encoding）；
源文件全程只读、从不写回（FR-12）；跨目录复用=入口 sys.path 注入
<脚本根>/../tdr_engine（B5/T-02-a：源树与发布包两形态同构）。
"""

import io
import json
import hashlib
import os
import re
import sys
import zipfile
from typing import Any, Dict, List, Optional, Tuple

sys.path.insert(0, os.path.normpath(os.path.join(
    os.path.dirname(os.path.abspath(__file__)), "..", "tdr_engine")))

import tdroox  # noqa: E402
import tdrrules  # noqa: E402

# manifest 输入上限默认值（S5-3/H-16：超限 M1 拒载；digest 侧写入 manifest）
INPUT_LIMITS = {
    "max_parts": 200,            # 部件数上限
    "max_part_bytes": 52428800,  # 单部件 50MB
    "max_total_bytes": 524288000,  # 容器解压总体积 500MB
    "max_ratio": 200,            # 解压比率（解压后/压缩后）上限
}

# 资产化部件的容器内落位映射（T-01 默认去向表；逐字节资产）
_ASSET_MAP = [
    (r"^word/styles\.xml$", "assets/styles.xml"),
    (r"^word/numbering\.xml$", "assets/numbering.xml"),
    (r"^word/settings\.xml$", "assets/settings.xml"),
    (r"^word/fontTable\.xml$", "assets/fontTable.xml"),
    (r"^word/webSettings\.xml$", "assets/webSettings.xml"),
    (r"^word/footnotes\.xml$", "assets/footnotes.xml"),
    (r"^word/endnotes\.xml$", "assets/endnotes.xml"),
    (r"^word/customizations\.xml$", "assets/customizations.xml"),
    (r"^word/attachedToolbars\.bin$", "assets/attachedToolbars.bin"),
    (r"^word/_rels/customizations\.xml\.rels$", "assets/rels/customizations.xml.rels"),
    (r"^word/_rels/document\.xml\.rels$", "assets/rels/document.xml.rels"),
    (r"^word/theme/(.+)$", r"assets/theme/\1"),
    (r"^word/media/(.+)$", r"assets/media/\1"),
    (r"^word/embeddings/(.+)$", r"assets/media/embeddings/\1"),
    (r"^word/header(\d+)\.xml$", r"assets/headers/header\1.xml"),
    (r"^word/footer(\d+)\.xml$", r"assets/footers/footer\1.xml"),
    (r"^customXml/_rels/(.+)$", r"assets/customXml/_rels/\1"),
    (r"^customXml/(.+)$", r"assets/customXml/\1"),
    (r"^docProps/(.+)$", r"assets/docProps/\1"),
]


def sha1_bytes(data):
    # type: (bytes) -> str
    return hashlib.sha1(data).hexdigest()


def asset_store_name(source_part):
    # type: (str) -> Optional[str]
    for pat, repl in _ASSET_MAP:
        m = re.match(pat, source_part)
        if m:
            return re.sub(pat, repl, source_part)
    return None


class DigestBlocked(Exception):
    """E6 前置校验阻断（可读原因，非 0 退出码，不产出任何文件）"""

    def __init__(self, reason):
        # type: (str) -> None
        super(DigestBlocked, self).__init__(reason)
        self.reason = reason


# ---------------------------------------------------------------------------
# ⓪ E6 提炼输入前置校验（03 §4.2-⓪，C2：三检查全过才进资产提取）
# ---------------------------------------------------------------------------

def verify_input(src_docx_path):
    # type: (str) -> Tuple[zipfile.ZipFile, bool]
    """扩展名→读试开→占用探测；失败抛 DigestBlocked（可读原因）。
    校验通过后源文件全程只读（消化工具从不写回，FR-12）。
    REF-01（C15）占用探测放宽：读模式试开（"rb"）为口径——共享可读即放行，
    返回值第二项=是否"可读但存在写锁/只读属性"（True 时由 digest 在消化报告
    追加编辑中提示）；rb 仍 PermissionError=真不可读（独占锁或权限限制）→阻断。"""
    if not os.path.isfile(src_docx_path):
        raise DigestBlocked(u"源文件不存在：%s" % src_docx_path)
    ext = os.path.splitext(src_docx_path)[1].lower()
    if ext == ".doc":
        raise DigestBlocked(
            u"源文件为 .doc 老格式：请先在 Word 中另存为 .docx 后重试（%s）" % src_docx_path)
    if ext != ".docx":
        # R3X-05①：扩展名展示统一带前导点+直引号（与向导步① GUI 文案逐字一致——
        # FR-251"E5/E6 负例文案与 CLI 一致"口径；原 %r 为 '.txt' repr 单引号形态）
        raise DigestBlocked(
            u"扩展名必须为 .docx（当前 \"%s\"）：请确认文件格式，.doc 请先另存为 .docx" % ext)
    # 占用探测（REF-01/C15：读模式试开——Word 打开 docx 只加写锁、允许共享读，
    # 此前写模式试开把"可安全读"场景误判阻断，与 FR-12 只读不写回相悖；
    # 只读属性文件现在可正常消化）
    try:
        with open(src_docx_path, "rb"):
            pass
    except PermissionError:
        # 独占锁/权限限制下连共享读也不可得——真正不可读，阻断（不再提
        # "解除占用/只读"：只读属性文件已在上一步试开中放行）
        raise DigestBlocked(u"源文件不可读（独占锁或权限限制），请检查后重试")
    except OSError as e:
        raise DigestBlocked(u"源文件不可读：%s" % e)
    src_write_locked = False
    try:
        with open(src_docx_path, "r+b"):
            pass
    except (PermissionError, OSError):
        # 可读但写不开=被 Word 等以写锁占用（共享读）或只读属性——不阻断，
        # digest 按磁盘最近保存版本消化并在报告追加提示
        src_write_locked = True
    # 试解包（伪 zip/加密 OOXML=CFB 容器/损坏 → 阻断）
    try:
        z = zipfile.ZipFile(src_docx_path, "r")
    except Exception as e:
        raise DigestBlocked(u"文件损坏或非 docx 格式（无法按 zip 解包）：%s" % e)
    names = set(z.namelist())
    missing = [n for n in ("[Content_Types].xml", "word/document.xml") if n not in names]
    if missing:
        z.close()
        raise DigestBlocked(u"文件损坏或非 docx 格式（缺少部件 %s）" % ", ".join(missing))
    return z, src_write_locked


# ---------------------------------------------------------------------------
# ② 正文切块：配对栈并块（域/书签边界永不切穿，B1 优先级）
# ---------------------------------------------------------------------------

class Block(object):
    """内容块：1..n 个顶层片段的字节原样聚合。

    kind：para/table/sectpr/fieldgroup（多片段并块）；heading：块内首个
    章级标题段文本（chapter）/子节标题文本（subsection）；chapter：章序号
    （首个章标题前=0）。"""

    def __init__(self, blk_id):
        # type: (str) -> None
        self.id = blk_id                  # type: str
        self.frags = []                   # type: List[Tuple[str, str]]  # (tag, xml)
        self.kind = "para"                # type: str
        self.style = ""                   # type: str
        self.is_heading = False           # type: bool   # styleId=1 章级
        self.is_subsection = False        # type: bool   # af7 子节
        self.heading_text = ""            # type: str
        self.chapter = 0                  # type: int
        self.text = ""                    # type: str

    def xml(self):
        # type: () -> str
        return "".join(x for _, x in self.frags)


def split_blocks(body, style_outline=None):
    # type: (str, Optional[Dict[str, int]]) -> Tuple[List[Block], List[str]]
    """body 顶层片段线性扫描 → 块列表。配对栈规则（03 §4.2-①）：
    处于未闭合域对/书签对内部的片段并入当前块；并块吞并章标题段或表格时
    记 warn（B1：不静默）。返回 (blocks, warns)。
    style_outline：styles.xml 直读的 styleId→outlineLvl 映射（【3a 章标题
    样式自适应 2026-11-19】章级=outlineLvl 0、子节=outlineLvl 1；兼容集合制
    ——htsy 旧样式硬编码 "1"/"af7" 继续命中不删除，outline 面只增加识别：
    htsy 样式 "1"/"af7" 自身即 outlineLvl 0/1，两面同判=输出零漂移；
    af9（outlineLvl 2）两面均不命中=零漂移）。None/缺项=仅旧样式口径。"""
    warns = []
    frags = tdroox.top_level_children(body)
    blocks = []   # type: List[Block]
    cur = None    # type: Optional[Block]
    fld_depth = 0
    bm_depth = 0
    for fi, (tag, a, b) in enumerate(frags):
        frag = body[a:b]
        # CC-04：域/书签配对计数在掩码副本上进行（注释/CDATA 内伪 fldChar/
        # bookmark 不污染配对栈）；块内容仍存原文 frag
        frag_m = tdroox.mask_opaque(frag)
        fb = len(re.findall(r'<w:fldChar w:fldCharType="begin"', frag_m))
        fe = len(re.findall(r'<w:fldChar w:fldCharType="end"', frag_m))
        bs = len(re.findall(r"<w:bookmarkStart ", frag_m))
        be = len(re.findall(r"<w:bookmarkEnd ", frag_m))
        merged = (fld_depth > 0 or bm_depth > 0) and cur is not None
        if merged:
            if tag == "w:tbl":
                warns.append(u"片段 #%d 所在表格被并入域组（域/书签配对优先，"
                             u"块 %s 不再按独立表格处理）" % (fi, cur.id))
            cur.frags.append((tag, frag))
            cur.kind = "fieldgroup"
        else:
            cur = Block("blk_%03d" % len(blocks))
            cur.frags.append((tag, frag))
            blocks.append(cur)
        fld_depth += fb - fe
        bm_depth += bs - be
        if fld_depth < 0 or bm_depth < 0:
            warns.append(u"片段 #%d 出现未配对的域/书签闭合标签（模板域标签不配对，已按容错处理）" % fi)
            fld_depth = max(fld_depth, 0)
            bm_depth = max(bm_depth, 0)
    # 块元信息：kind/style/heading/text
    for blk in blocks:
        xml = blk.xml()
        if len(blk.frags) > 1:
            blk.kind = "fieldgroup"
        elif blk.frags[0][0] == "w:tbl":
            blk.kind = "table"
        elif blk.frags[0][0] == "w:sectPr":
            blk.kind = "sectpr"
        else:
            blk.kind = "para"
        sm = re.search(r'<w:pStyle w:val="([^"]+)"/>', xml)
        blk.style = sm.group(1) if sm else ""
        blk.text = tdroox.fragment_text(xml)
        if blk.kind in ("para", "fieldgroup"):
            # 【3a 章标题样式自适应 2026-11-19】兼容集合制：旧硬编码样式
            # （htsy 章="1"/子节="af7"）继续命中+outlineLvl 兜底（章=0/子节=1，
            # 改版模板章="2"/子节="3" 形态）；两面对同一样式同判=htsy 零漂移
            _ol = (style_outline or {}).get(blk.style)
            if blk.style == "1" or _ol == 0:
                blk.is_heading = True
                blk.heading_text = blk.text.strip()
            elif blk.style == "af7" or _ol == 1:
                blk.is_subsection = True
                blk.heading_text = blk.text.strip()
    # 章序号：章级标题段所在块起新章；首章标题前=0
    chapter = 0
    for blk in blocks:
        if blk.is_heading:
            chapter += 1
        blk.chapter = chapter
    return blocks, warns


# ---------------------------------------------------------------------------
# ③ 跨 run 高亮归并（R-a 域硬边界）+ 占位扫描
# ---------------------------------------------------------------------------

def scan_block_spans(blk):
    # type: (Block) -> Dict[str, Any]
    """块内高亮扫描：逐"文本单元"（para 块=整块；table 块=逐单元格逐段）
    归并高亮跨度（tdroox.merge_highlight_spans 的 R-a 域硬边界语义），
    同时归类空 w:t 高亮 run 与段落标记高亮（128 处高亮会计学，03 §0）。
    返回 {spans:[…], hl_text_runs, hl_empty_runs, hl_para_marks, hl_break_runs,
    has_seq_span}"""
    spans = []                 # type: List[Dict[str, Any]]
    hl_empty = 0
    hl_field = 0
    hl_mark = 0
    hl_break = 0               # CA-04②：高亮 text+br run（不参与跨度归并，单独计数）
    units = []                 # type: List[Tuple[str, str]]  # (cell, para_xml)
    xml = blk.xml()
    if blk.kind == "table":
        for ra, rb in tdroox.child_spans(xml, "w:tr"):
            row = xml[ra:rb]
            for ca, cb in tdroox.child_spans(row, "w:tc"):
                cell = row[ca:cb]
                for pa, pb in tdroox.child_spans(cell, "w:p"):
                    units.append(("cell", cell[pa:pb]))
    else:
        for pa, pb in tdroox.child_spans(xml, "w:p"):
            units.append(("", xml[pa:pb]))
    for cell, para in units:
        runs = tdroox.iter_runs(para)
        for sp in tdroox.merge_highlight_spans(runs):
            spans.append({
                "text": sp["text"],
                "run_range": [sp["run_range"][0], sp["run_range"][1]],
                "in_field": sp["in_field"],
                "in_field_result": sp["in_field_result"],
                "cell": cell,
            })
        for r in runs:
            if (not r.has_text) and r.highlight and r.fld is None and r.instr is None:
                hl_empty += 1
            if r.highlight and (r.fld is not None or r.instr is not None):
                hl_field += 1
            # CA-04②：含 br/tab 的高亮文本 run 不入跨度（跨度永不跨界）——
            # 计入 hl_break 保持会计学闭合（accounted=总数）
            if r.highlight and r.has_text and r.has_break \
                    and r.fld is None and r.instr is None:
                hl_break += 1
        # 域字符/instrText 自身高亮（H-01：空 w:t run 的主因=题注域体）
        if tdroox.para_mark_highlight(para):
            hl_mark += 1
    return {"spans": spans, "hl_empty_runs": hl_empty, "hl_para_marks": hl_mark,
            "hl_field_runs": hl_field, "hl_break_runs": hl_break}


# ---------------------------------------------------------------------------
# 建议键名映射（T-05/T-08：digest 候选专项建议；人工确认检查单 D-18 把关）
# ---------------------------------------------------------------------------

# 短语 → 建议槽声明（dict 形态与 rules.json 槽字段一致；occurrence 占位在
# 生成阶段按实测出现次数填 1/"all"）
_SUGGEST_TEXT = {
    u"（自动输出软件名称）": {"bind": "model_stats.software_name",
                              "note": u"双值句首期单键单值，页签①可录入覆盖（D-24①）"},
    u"（自动输出单元类型）": {"bind": "manual_fields.element_type",
                              "note": u"U-06：人工补录/规则默认值，不得标缺"},
    u"（节点数）": {"bind": "model_stats.node_count"},
    u"（单元数）": {"bind": "model_stats.element_count"},
    # 【工况级 manual 槽补丁 2026-11-18】per_case=true=锚点语义为"每工况独立值"
    # （知识载体=本建议表，非逻辑硬编码槽名单；消化期仅当该锚点**位于循环章范围
    # 内**时生效：槽打 case_scope=true + manual_fields.* 绑定改写为 case.texts.<叶>
    # 每工况通道——键形契约与引擎消费侧一致：Ctx.resolve case.* 前缀逐段下钻
    # cases[case_i-1]，Collector routeCaseText case.texts.→texts 子树，tdrrules
    # 数据字典 case.texts.* 模板键放行）。model_stats.*/单元类型等模型级不变量
    # 锚点虽也在章内但不带 per_case（值为工况不变量=全局单值，槽声明零漂移，
    # GUI 显示归基础区）；非循环章内的 per_case 锚点不触发（保持全局单值口径）。
    u"（载荷类型）": {"bind": "case.load_type", "per_case": True,
                     "note": u"循环模板块内实例键（case.{i} 改写）"},
    u"（约束形式描述）": {"bind": "manual_fields.constraint_desc",
                          "per_case": True},
    u"（加载形式描述）": {"bind": "manual_fields.load_case_desc",
                          "per_case": True,
                          "note": u"T-12②：字面为（加载形式描述）"},
    u"（计算方法）": {"bind": "manual_fields.calc_method",
                      "per_case": True},
    u"（剩余系数数值=材料极限/最大应力）": {"bind": "case.results.reserve_factor",
                                                "note": u"C7/D-4 首期标缺"},
    u"（）": {"bind": "case.results.displacement_max",
              "note": u"T-05：空括号占位专项建议键名 displacement_max"},
    # 【改版适配批 D-01~D-03 收内置 2026-11-25】改版模板三锚点原仅存于伴生
    # .suggest.jsonc——GUI 提炼不传 --suggest 仅靠同名自动发现，伴生缺失时
    # 容器无声明导致双软件名槽置灰（问题②闭环方案 B：收编进内置表，消除
    # 伴生随行依赖）。合并语义不变：_load_suggest_table 先 dict(_SUGGEST_TEXT)
    # 再并伴生（伴生优先），伴生同值覆盖零冲突（存量伴生文件保持不动仍生效）。
    # 双软件名槽显隐契约：容器 rules 层有 manual_fields.prepost_/solver_
    # software_name 声明→两槽可输入，无声明→置灰。
    u"（前后处理软件名称）": {"bind": "manual_fields.prepost_software_name",
                               "missing_policy": "keep_blank",
                               "note": u"改版适配批 D-01，2026-11-25 收内置：默认 MxSim"
                                       u"（GUI 预填可修改）；未提供=keep_blank 导出留空"},
    u"（求解器软件名称）": {"bind": "manual_fields.solver_software_name",
                             "missing_policy": "keep_blank",
                             "note": u"改版适配批 D-02，2026-11-25 收内置：空白客户自行输入"
                                     u"（未填=keep_blank 导出留空，不写占位符不打警告）"},
    u"（位移最大值）": {"bind": "case.results.displacement_max",
                        "note": u"改版适配批 D-03，2026-11-25 收内置：归一化后为"
                                u"“位移最大值”，与空括号“（）”归一化不相等，需显式条目"},
    u"XXX": {"bind": "manual_fields.project_subject",
             "note": u"D-24②：未录入=保留原文+告警（missing_policy=keep_highlight）"},
}


# ---------------------------------------------------------------------------
# T0a 建议表外置（伴生覆盖内置）+ 归一化匹配；T0b 锚点质量 lint
# ---------------------------------------------------------------------------

def normalize_anchor_text(text):
    # type: (str) -> str
    """锚点字面归一化（T0a 匹配口径）：去首尾空白→全角括号折半角→
    去全部半角/全角括号与内部空白后比较（仅用于建议表匹配，槽 anchor
    match 声明仍保持源字面，引擎契约不变）。"""
    t = text.strip()
    t = t.replace(u"（", "(").replace(u"）", ")")
    t = re.sub(r"[\s()]+", "", t)
    return t


def _lint_anchor_text(text):
    # type: (str) -> Optional[str]
    """锚点字面质量检查（T0b lint，不阻断）：返回问题原因或 None。
    归一化后为空（如"（）"）/疑似占位泛词（XXX/NNN/待定/TODO）/归一化
    后长度<2 → 均出 WARNING 进 warns 通道（digest 报告+向导可见）。"""
    n = normalize_anchor_text(text)
    if n == u"":
        return u"归一化后为空（如空括号占位），引擎无法据其定位语义"
    up = n.upper()
    if (re.match(r"^X{3,}$", up) or re.match(r"^N{3,}$", up)
            or u"待定" in text or u"TODO" in up):
        return u"疑似占位泛词（XXX/NNN/待定/TODO 类）"
    if len(n) < 2:
        return u"匹配文字过短（少于 2 字），过于含糊，易误匹配"
    return None


def _load_suggest_table(src_docx_path, suggest_path, warns):
    # type: (str, Optional[str], List[str]) -> Tuple[Dict[str, Any], Dict[str, Any]]
    """T0a：装载建议表（内置+伴生逐条合并，伴生优先）。
    伴生来源：显式 --suggest 路径，或缺省=源 docx 同目录同名
    XXX.suggest.jsonc 自动发现。JSONC 口径=整行 # 或 // 注释剥离
    （与 rules.jsonc/project_config 同源，不支持行尾注释）。
    伴生文件不存在（仅显式指定时告警）/解析失败/条目非法→内置表+WARNING，
    不阻断。返回 (merged_table, meta)；meta 含来源与伴生文件 sha1（写入
    manifest/report 溯源）。"""
    table = dict(_SUGGEST_TEXT)   # 浅拷贝：内置条目只读共享
    companion = suggest_path
    if companion is None:
        cand = os.path.splitext(src_docx_path)[0] + u".suggest.jsonc"
        if os.path.isfile(cand):
            companion = cand
    if companion is None:
        return table, {"source": "builtin", "companion": None, "sha1": None}
    if not os.path.isfile(companion):
        # 自动发现路径仅存在才装载（无告警噪音）；显式传参不存在必须告警
        if suggest_path is not None:
            warns.append(u"伴生建议表文件不存在，改用内置建议表：%s"
                         % companion)
        return table, {"source": "builtin", "companion": None, "sha1": None}
    try:
        with io.open(companion, "r", encoding="utf-8-sig") as f:
            raw = f.read()
        clean = "\n".join(
            ln for ln in raw.splitlines()
            if not ln.lstrip().startswith(u"#") and not ln.lstrip().startswith(u"//"))
        data = json.loads(clean)
        if (not isinstance(data, dict)
                or not isinstance(data.get("suggest"), dict)):
            raise ValueError(u"顶层须为对象且含 \"suggest\" 对象（字面→{bind,note}）")
        n_merged = 0
        for key, entry in data["suggest"].items():
            if (not isinstance(key, str) or not isinstance(entry, dict)
                    or not isinstance(entry.get("bind"), str) or not entry["bind"]):
                warns.append(u"伴生建议表条目格式有误（缺键名或不是对象），已跳过：%r"
                             % (key,))
                continue
            table[key] = {"bind": entry["bind"]}
            if entry.get("note"):
                table[key]["note"] = entry["note"]
            # 【工况级 manual 槽补丁】per_case 标志伴生可覆盖（工况级语义知识
            # 随建议表外置；仅 bool 真值透传，其余字段不进槽声明=槽面零漂移）
            if entry.get("per_case"):
                table[key]["per_case"] = True
            # 【改版模板适配批 2026-11-19】missing_policy 伴生透传（新缺项策略
            # keep_blank 等枚举值随建议表外置；非法值告警剥离不阻断——槽面
            # 契约由 tdrrules.MISSING_POLICY_ENUM 校验兜底）
            _mp = entry.get("missing_policy")
            if _mp:
                if _mp in tdrrules.MISSING_POLICY_ENUM:
                    table[key]["missing_policy"] = _mp
                else:
                    warns.append(u"伴生建议表条目 %r 的缺项策略 %r 非法"
                                 u"（允许值 %s），已忽略" % (key, _mp,
                                 u"/".join(tdrrules.MISSING_POLICY_ENUM)))
            n_merged += 1
        meta = {"source": "companion", "companion": os.path.basename(companion),
                "sha1": sha1_bytes(raw.encode("utf-8")),
                "entries": len(table), "merged": n_merged}
        sys.stdout.write(u"[digest] 建议表：伴生 %s（合并 %d 条，总 %d 条，伴生覆盖内置）\n"
                         % (meta["companion"], n_merged, len(table)))
        sys.stdout.flush()
        return table, meta
    except Exception as e:
        warns.append(u"伴生建议表文件解析失败，改用内置建议表（%s）：%s"
                     % (os.path.basename(companion), e))
        return dict(_SUGGEST_TEXT), {"source": "builtin", "companion": None,
                                     "sha1": None}


def _suggest_lookup(table, text, warns):
    # type: (Dict[str, Any], str, List[str]) -> Optional[Dict[str, Any]]
    """建议表查找（T0a 匹配口径）：字面精确命中优先；否则归一化匹配，
    唯一命中即用（新命中，附 WARNING 供人工确认）；一字面归一化命中多条
    建议=取第一条+WARNING。未命中返回 None（槽声明不产出）。"""
    sug = table.get(text)
    if sug is not None:
        return sug
    n = normalize_anchor_text(text)
    if not n:
        return None
    hits = [k for k in table if normalize_anchor_text(k) == n]
    if not hits:
        return None
    if len(hits) == 1:
        warns.append(u"建议表按近似匹配命中（非逐字一致）：匹配文字 %r → 建议条目 %r"
                     u"（键名=%s，需人工确认）" % (text, hits[0], table[hits[0]]["bind"]))
        return table[hits[0]]
    warns.append(u"匹配文字 %r 按近似匹配命中 %d 条建议（%s），取第一条 %r（键名=%s，"
                 u"需人工确认）" % (text, len(hits), u"/".join(hits[:4]),
                                    hits[0], table[hits[0]]["bind"]))
    return table[hits[0]]


def _table_facts(blk):
    # type: (Block) -> Dict[str, Any]
    """表格事实回读（T-09/C3-03：行列/gridSpan/表头高亮格/vMerge 行组/OLE）"""
    xml = blk.xml()
    grid = re.findall(r'<w:gridCol w:w="(\d+)"/>', xml)
    rows_out = []
    v_merge = {}
    # 【表格横向合并补丁 2026-11-19】逐行物理格 gridSpan 收集（键 "r{行}c{网格列}"
    # →跨列数，命名风格与 v_merge 同源；c 键=网格起始列=行内前格跨列累计，非物理格
    # 序——有横向合并的行二者不同）。GUI 表头行按此跨列展开命名，幻影序号列消失。
    col_span = {}
    header_hl = False
    ole = False
    # 【表8 工况化 2026-11-19】OLE 格逐格定位（"r{行}c{列}"列表）——GUI 编辑器
    # 占位提示（编辑禁用）与"OLE 逐工况保留"声明的数据源（htsy 表8=表头 r0c3）
    ole_cells = []
    for ri, (ra, rb) in enumerate(tdroox.child_spans(xml, "w:tr")):
        row = xml[ra:rb]
        cells = []
        gcol = 0
        for ci, (ca, cb) in enumerate(tdroox.child_spans(row, "w:tc")):
            cell = row[ca:cb]
            vm = re.search(r'<w:vMerge(?:\s+w:val="(\w+)")?\s*/>', cell)
            gs = re.search(r'<w:gridSpan w:val="(\d+)"/>', cell)
            if gs and int(gs.group(1)) > 1:
                col_span["r%dc%d" % (ri, gcol)] = int(gs.group(1))
            gcol += int(gs.group(1)) if gs else 1
            hl_cells = len(re.findall(r'w:highlight[^>]*w:val="yellow"', cell))
            if vm:
                v_merge["r%dc%d" % (ri, ci)] = vm.group(1) or "continue"
            if ri == 0 and hl_cells:
                header_hl = True
            if "<w:object" in cell:
                ole = True
                ole_cells.append("r%dc%d" % (ri, ci))
            cells.append(tdroox.fragment_text(cell))
        rows_out.append(cells)
    grid_span = {}
    m = re.search(r"<w:tr[ >].*?</w:tr>", xml, re.S)
    if m:
        for ci, (ca, cb) in enumerate(tdroox.child_spans(m.group(0), "w:tc")):
            gs = re.search(r'<w:gridSpan w:val="(\d+)"/>', m.group(0)[ca:cb])
            if gs and gs.group(1) != "1":
                grid_span[str(ci)] = int(gs.group(1))
    # 【工况表格原样复刻补丁 2026-11-19】表头行底纹色（首个非 auto 的 w:shd
    # w:fill；无底纹=None→GUI 用默认浅灰观感）+ 网格列宽（w:gridCol 原值，
    # GUI 按比例设列宽近似 Word 观感）——低成本直出，均入 table_meta。
    header_fill = None
    m0 = re.search(r"<w:tr[ >].*?</w:tr>", xml, re.S)
    if m0:
        for f in re.findall(r'<w:shd [^>]*w:fill="([0-9A-Fa-f]{6})"', m0.group(0)):
            if f.upper() != "AUTO":
                header_fill = f
                break
    return {
        "block": blk.id,
        "order": -1,   # 由调用方回填（blocks 序）
        "rows": len(rows_out),
        "cols": len(grid),
        "text": "".join("".join(r) for r in rows_out),
        "header_text": rows_out[0] if rows_out else [],
        "all_text": rows_out,
        "header_fill": header_fill,
        "col_widths": [int(w) for w in grid],
        "grid_span": grid_span,
        "col_span": col_span,
        "header_cells_hl": header_hl,
        "v_merge": v_merge,
        "has_ole": ole,
        "ole_cells": ole_cells,
    }


def _match_case_chapter_heading(heading_text):
    # type: (str) -> Optional[str]
    """【B2 已落实】工况N 章标题匹配：剥除章号（与 literal 提取同源
    ^[\\d.\\s]+，:552-554）后匹配 ^工况\\s*[0-9一二三四五六七八九十]+\\s*(校核.*)?$。
    覆盖"工况一校核"/"6 工况三校核"（htsy 实际形态）/"工况 2"三形态；
    命中返回剥章号后形态（探测证据用），未命中返回 None。"""
    t = re.sub(r"^[\d.\s]+", "", str(heading_text or "")).strip()
    if re.match(u"^工况\\s*[0-9一二三四五六七八九十]+\\s*(校核.*)?$", t):
        return t
    return None


def _suggest_loop_chapter(blocks, tables):
    # type: (List[Block], List[Dict[str, Any]]) -> Tuple[Optional[Dict[str, Any]], List[str], List[Dict[str, Any]]]
    """循环章候选草稿启发式（advisory，人工确认 D-18）：
    - template_range：含"工况一"字面的章标题 → 到下一章标题前；
    - exclude_subsections：体为"（同上）/同上"的死子节；
    - dead_chapters：正文整体≈"同上"的废弃章 +【FR-04 根因补口】自 to_head 起
      连续命中"工况N 模式"（_match_case_chapter_heading）的章**无条件废弃**
      （不看体文本——空体/"同上"/实拷贝三形态全覆盖；to_before_heading 维持
      =首个命中章标题不顺移：引擎 dead 移除仅作用于 prefix/suffix（引擎
      :1263-1264），死章落入 template_range 会被逐工况克隆）；
    - literal_rewrite：从模板块提取重复工况名字面（章标题去编号/校核）。
    返回 (loop 声明或 None, warns, loop_detect_evidence)——证据仅入消化报告
    不入 rules（防引擎侧未知键消费歧义）。"""
    warns = []
    evidence = []   # type: List[Dict[str, Any]]
    tpl_head = None
    dead = []
    for blk in blocks:
        if blk.is_heading and u"工况一" in blk.heading_text:
            tpl_head = blk
            break
    if tpl_head is None:
        return None, warns, evidence
    # 范围终点：tpl_head 之后第一个章标题块
    to_head = None
    for blk in blocks:
        if blk.chapter > tpl_head.chapter and blk.is_heading:
            to_head = blk
            break
    if to_head is None:
        return None, warns, evidence
    excludes = []
    range_blocks = [b for b in blocks
                    if tpl_head.chapter <= b.chapter < to_head.chapter]
    i = 0
    while i < len(range_blocks):
        blk = range_blocks[i]
        if blk.is_subsection:
            body_until = []
            j = i + 1
            while j < len(range_blocks) and not range_blocks[j].is_subsection \
                    and not range_blocks[j].is_heading:
                body_until.append(range_blocks[j])
                j += 1
            joined = "".join(b.text.strip() for b in body_until)
            if joined.replace(u"（同上）", "").replace(u"同上", "").strip() == "" and body_until:
                excludes.append(blk.heading_text)
            i = j
        else:
            i += 1
    # 【FR-04 根因补口·B2】自 to_head 起连续扫描章标题：命中"工况N 模式"的章
    # 无条件并入 dead（体文本长度仅作证据记录）；至第一个非命中章止。
    max_ch = max(b.chapter for b in blocks)
    pattern_dead = set()   # type: set
    for ch_no in range(to_head.chapter, max_ch + 1):
        ch_blocks = [b for b in blocks if b.chapter == ch_no]
        if not ch_blocks:
            continue
        head_blk = ch_blocks[0]
        joined = "".join(b.text.strip() for b in ch_blocks[1:] if not b.is_heading)
        stripped = _match_case_chapter_heading(head_blk.heading_text)
        if stripped is not None:
            pattern_dead.add(head_blk.heading_text)
            dead.append(head_blk.heading_text)
            evidence.append({"chapter": ch_no, "heading": head_blk.heading_text,
                             "stripped": stripped, "matched": True,
                             "body_len": len(joined), "dead": True})
            continue
        # 非命中章：维持原判定（体≈"同上"才废弃，不扩大废弃面），扫描止点
        non_pattern_dead = bool(joined) and \
            joined.replace(u"同上", u"").strip() == u""
        if non_pattern_dead and head_blk.heading_text not in pattern_dead:
            dead.append(head_blk.heading_text)
        evidence.append({"chapter": ch_no, "heading": head_blk.heading_text,
                         "stripped": None, "matched": False,
                         "body_len": len(joined),
                         "dead": non_pattern_dead})
        break
    # 非工况N 章 dead 判断：自扫描止点之后的章维持原判定（htsy 实测
    # dead=第 7 章=to_before_heading 所指章本身——该章命中工况N 模式，
    # 由上分支无条件废弃，与原判定结果一致）
    stop_ch = evidence[-1]["chapter"] if evidence else to_head.chapter
    for ch_no in range(stop_ch + 1, max_ch + 1):
        ch_blocks = [b for b in blocks if b.chapter == ch_no]
        if not ch_blocks:
            continue
        joined = "".join(b.text.strip() for b in ch_blocks[1:] if not b.is_heading)
        if joined and joined.replace(u"同上", u"").strip() == u"":
            if ch_blocks[0].heading_text not in pattern_dead:
                dead.append(ch_blocks[0].heading_text)
    # literal 字面：章标题去编号/空格/"校核" 后的工况名
    literal = re.sub(r"^[\d.\s]+", "", tpl_head.heading_text)
    literal = literal.replace(u"校核", u"").strip()
    loop = {
        "id": "case_check",
        "template_range": {
            "from_heading": tpl_head.heading_text,
            "to_before_heading": to_head.heading_text,
            "exclude_subsections": excludes,
        },
        "dead_chapters": dead,
        "output_form": "full_chapter_per_case",
        "literal_rewrite": [
            {"match": literal, "scope": "template_range",
             "rewrite_to": "case.{i}.name"},
        ],
        "instance_key": "dataset.cases",
        "instance_binding": "case.{i}",
        "renumber": {"heading": "literal:K_i=5+i",
                     "subsection": "literal:K_i.{1,2,3}",
                     "following_shift": True},
        "static_enum_policy": "keep_and_warn",
    }
    if literal != u"工况一":
        warns.append(u"循环章工况名自动识别=%r（预期 工况一，请人工确认）" % literal)
    return loop, warns, evidence


def _nearest_caption_after(blocks, idx):
    # type: (List[Block], int) -> Optional[str]
    """【S6 已落实】同章向后最近"图N"题注段号（htsy 块序实证：题注跟随锚点
    ——mesh 占位段→图6、形态 3 表→图8）；越章标题即止，取不到=None。"""
    if idx is None or idx < 0 or idx >= len(blocks):
        return None
    ch0 = blocks[idx].chapter
    for j in range(idx + 1, len(blocks)):
        b = blocks[j]
        if b.is_heading and b.chapter > ch0:
            return None
        # 【3c 泛化 2026-11-19】fieldgroup 题注块补入扫描面（改版模板 SEQ 题注
        # 为域组并块形态；htsy 题注均为纯段=扫描序零变化）
        if b.kind in ("para", "fieldgroup"):
            txt = b.text.strip()
            m = re.match(r"^(图\d+)", txt)
            if m:
                return m.group(1)
            # 【补丁 2026-11-18】SEQ 域形态题注识别（用户实测 htsy 模板 6 题注全
            # 未命中：编号在 SEQ 域内，纯文本 `^图\d+` 扫描不命中→figure_no 全空
            # 降级）。低成本增强：段文本以"图"开头（编号在域缓存结果 w:t 或带
            # 空格"图 6"），或段落含 SEQ instrText（SEQ 域名自带图号"SEQ 图6"）时，
            # 从文本/域 XML 回收图号；取不到数字不误报（返回继续向后扫）。
            if txt.startswith(u"图") or u"SEQ" in b.xml():
                px = b.xml()
                m2 = (re.search(u"图\\s*(\\d+)", txt)
                      or re.search(r"SEQ\s*图\s*(\d+)", px))
                if m2:
                    return u"图%s" % m2.group(1)
    return None


def _figure_attach(slot, figure_no, sub_index=""):
    # type: (Dict[str, Any], str, str) -> Dict[str, Any]
    """【FR-11】图片槽 figure_no/sub_index 附着（向后兼容附加字段，
    O4 免升版论证；GUI 图号命名/D-18 展示消费）。"""
    slot["figure_no"] = figure_no
    if sub_index:
        slot["sub_index"] = sub_index
    return slot


def _suggest_image_slots(blocks, tables):
    # type: (List[Block], List[Dict[str, Any]]) -> Tuple[List[Dict[str, Any]], List[str]]
    """图片槽候选草稿（三形态，T-08/D-10）：
    形态1=占位段落文本（（网格划分图））；形态2=空段落坐标（题注"图N"前
    的纯空段——排除已含图/既存候选）；形态3=表格坐标（含 A）~D）子题注的
    结果图注表）。返回 (槽声明列表, warns)。
    【FR-11/S6】figure_no 附着=同章向后最近题注段（_nearest_caption_after）；
    形态 2 直取触发题注号；【Q1 语义修订：动态子图 2026-11-19】形态 3 四格
    与形态 2 多空段游程均合并为单一动态子图槽（subs=dynamic，一个图号一个
    锚点，子图数运行时动态）；
    取不到=figure_no="" + WARNING（不阻断，FR-13③ 降级现命名）。
    【R1-F12/B-27】移除死参数 loop_literal（全程未消费）。"""
    slots = []   # type: List[Dict[str, Any]]
    img_warns = []   # type: List[str]
    # 形态 1
    mesh_blk_idx = None   # type: Optional[int]
    for i, blk in enumerate(blocks):
        if blk.kind != "para":
            continue
        if u"（网格划分图）" in blk.text:
            mesh_blk_idx = i
            slots.append({
                "kind": "image", "bind": "image.mesh.path",
                "anchor": {"match": u"（网格划分图）"},
                "size": {"policy": "fit_section_width"},
                "missing_policy": "dash_and_warn",
            })
            break
    if mesh_blk_idx is not None:
        fig = _nearest_caption_after(blocks, mesh_blk_idx) or u""
        _figure_attach(slots[-1], fig)
        if not fig:
            img_warns.append(u"图片槽 image.mesh 未找到同章题注，图号留空"
                             u"（截图将改用槽位名称命名，需人工确认）")
    # 形态 3：含 A）/B）/C）/D）子题注的表
    sub_caps = [u"A）", u"B）", u"C）", u"D）"]
    for t in tables:
        joined = t.get("text", "")
        if all(c in joined for c in sub_caps) and t["has_ole"] is False:
            # 【Q1 语义修订：动态子图 2026-11-19】一个图号=报告一个图片位置
            # （模板一个锚点）；子图列表运行时动态生成——用户抓取/导入几张
            # 生成几张，按 a/b/c… 顺序编号。原同图号四格（a/b/c/d）锚点合并
            # 为单一槽：锚=表首格 r0c0（引擎在该格段内按序连续插入 N 张子图），
            # 槽标记 subs=dynamic；原四格冗余锚点在 _merged 标记合并说明（向导
            # 步③可见）。figure_no 附着逻辑不变。
            t_idx = next((i for i, b in enumerate(blocks) if b.id == t["block"]),
                         None)
            fig = _nearest_caption_after(blocks, t_idx) or u""
            if not fig:
                img_warns.append(u"图片槽表 %s 未找到同章题注，图号留空"
                                 u"（截图将改用槽位名称命名，需人工确认）"
                                 % t["block"])
            slots.append(_figure_attach({
                "kind": "image", "bind": "image.figs.path",
                "anchor": {"element": "table", "table_match": u"失稳模态",
                           "cell": "r0c0"},
                "size": {"policy": "fit_cell"},
                "missing_policy": "dash_and_warn",
                "subs": "dynamic",
                "_merged": [u"原形态3 四格锚点（r0c0/r0c1/r2c0/r2c1，bind "
                            u"image.buckle/disp/stress_c/stress_d.path，"
                            u"sub_index a/b/c/d）已合并为本单一动态子图槽"
                            u"（一个图号一个锚点，子图数运行时动态）"],
                "_note": u"失稳模态结果图注表动态子图槽（Q1 语义修订：模板一个"
                         u"锚点，用户截几张生成几张，a/b/c… 顺排）",
            }, fig))
            break
    # 形态 2：题注段（文本以 图N 开头且无 SEQ 域缺失）之前的纯空段。
    # 【Q1 语义修订：动态子图 2026-11-19】同一触发题注前连续多空段游程合并
    # 为单一动态子图槽（subs=dynamic，锚=游程首空段；原其余空段为冗余锚点，
    # 在 _merged 标记合并说明供向导步③可见；子图数运行时动态）。单空段
    # （htsy 形态）产出与现状逐字节一致（仅增 figure_no，零漂移锚）。
    # 触发面维持图7（htsy 实证映射），其余题注不产形态 2 候选（防未知模板
    # 零漂移破坏；D-18 人工添加兜底）。
    for i, blk in enumerate(blocks):
        if blk.kind != "para" or not blk.text.strip():
            continue
        if not re.match(r"^图\d+ ", blk.text.strip()):
            continue
        if u"图7" not in blk.text.strip():
            continue
        # 回收题注前连续空段游程（不含图/VML/高亮）
        run = []   # type: List[int]
        j = i - 1
        while j >= 0 and blocks[j].kind == "para" and not blocks[j].text.strip():
            px = blocks[j].xml()
            if ("<w:drawing" in px or "<w:pict" in px
                    or "<w:object" in px or "w:highlight" in px):
                break   # 已含图/占位非空段
            run.append(j)
            j -= 1
        run.reverse()   # 文档序
        if not run:
            continue
        m = re.match(r"^(图\d+)", blk.text.strip())
        fig = m.group(1) if m else u""
        if len(run) == 1:
            slots.append(_figure_attach({
                "kind": "image", "bind": "image.boundary.path",
                "anchor": {"element": "block_paragraph", "block": blocks[run[0]].id},
                "size": {"policy": "fit_section_width"},
                "missing_policy": "dash_and_warn",
                "_note": u"空段落坐标锚点（图7 模型边界及加载），digest 候选坐标人工确认",
            }, fig))
            break
        # 【Q1 语义修订：动态子图】多空段游程合并为单一动态子图槽（锚=游程
        # 首空段；其余空段=冗余锚点，_merged 标记说明）
        slots.append(_figure_attach({
            "kind": "image", "bind": "image.boundary.path",
            "anchor": {"element": "block_paragraph", "block": blocks[run[0]].id},
            "size": {"policy": "fit_section_width"},
            "missing_policy": "dash_and_warn",
            "subs": "dynamic",
            "_merged": [u"原 %d 个空段锚点（%s…%s）已合并为本单一动态子图槽"
                        u"（首空段 %s 为锚；子图数运行时动态，a/b/c… 顺排）"
                        % (len(run), blocks[run[0]].id, blocks[run[-1]].id,
                           blocks[run[0]].id)],
            "_note": u"空段落坐标锚点（图7 模型边界及加载，动态子图），"
                     u"digest 候选坐标人工确认",
        }, fig))
        break
    # 【3c 图片槽触发面泛化 2026-11-19（改版模板图3/图4 案例，评估 D-05）】
    # 新形态：题注标黄即插图锚——段文本头部（前 8 字符内）含图号（图\s*\d+，
    # 头部位置=题注形态判别，排除"如图N所示"正文句引用）且（段首为图号或段内
    # 含 SEQ 域）且段内存在高亮文本跨度（w:val="none" 不计=3d 判别后口径）
    # 且目录/超链接域块排除 → 产图槽候选（锚=题注段 block_paragraph，图入段尾，
    # figure_no 直取题注号）。图号已被既有形态（1/2/3）认领的不重复产槽
    # （htsy 图8 已被形态3 动态子图槽认领=零漂移护栏；htsy 图1/2/6/7 题注
    # 不标黄天然不触发；htsy 正文句"如图N所示"无 SEQ 且头部无图号双重排除）。
    # 注：改版模板图1/图2（空段+SEQ 题注，未标黄）与 htsy 图1/图2 形态同构，
    # 任何本形态泛化均无法区分——维持 literal 提示（空段落图片位）+D-18 人工
    # 添加，不做会改变 htsy 输出的触发面扩张。
    _claimed_figs = set()
    for _s in slots:
        _fn = str(_s.get("figure_no") or "")
        if _fn:
            _claimed_figs.add(_fn)
    for blk in blocks:
        if blk.kind not in ("para", "fieldgroup") or not blk.text.strip():
            continue
        cap = blk.text.strip()
        _m = re.search(u"图\\s*(\\d+)", cap[:8])
        if _m is None:
            continue   # 头部无图号（正文句引用排除）
        _px = blk.xml()
        if "PAGEREF" in _px or "HYPERLINK" in _px:
            continue   # 目录/超链接域块防误触
        if not (cap.startswith(u"图") or "SEQ" in _px):
            continue
        if not scan_block_spans(blk)["spans"]:
            continue   # 题注未标黄（3d 判别口径）
        fig = u"图%s" % _m.group(1)
        if fig in _claimed_figs:
            continue   # 既有形态已认领该图号（htsy 图8/改版图5 零漂移护栏）
        _claimed_figs.add(fig)
        slots.append(_figure_attach({
            "kind": "image", "bind": "image.fig%s.path" % _m.group(1),
            "anchor": {"element": "block_paragraph", "block": blk.id},
            "size": {"policy": "fit_section_width"},
            "missing_policy": "dash_and_warn",
            "_note": u"题注标黄插图锚（改版模板图x 形态泛化候选，图入题注段尾，"
                     u"人工确认）",
        }, fig))
    return slots, img_warns


_CASE_TABLE_BIND_HINTS = [
    # 表头文字→建议 bind（子串命中；顺序即优先级，未命中=keep_literal）
    (u"工况", "case.name"),
    (u"位置", "case.loads.position"),
    (u"轴力", "case.loads.end_load"),
    (u"端面载荷", "case.loads.end_load"),
    (u"外压", "case.loads.pressure"),
    (u"温度", "case.loads.temperature"),
    (u"应力峰值", "case.results.stress_peak"),
    (u"最大应力", "case.results.stress_peak"),
    (u"位移", "case.results.displacement_max"),
    (u"失稳", "case.results.buckling_mode"),
    (u"屈曲", "case.results.buckling_mode"),
    (u"剩余系数", "case.results.reserve_factor"),
]
_GLOBAL_TABLE_HINTS = (u"材料", u"剩余系数", u"许用应力")   # B1 排除集②：全局键语义词


def _stress_table_keyword_columns(header_text):
    # type: (List[str]) -> List[Dict[str, Any]]
    """【表格槽触发面泛化 2026-11-19】应力及强度剩余系数形表头的值列关键字
    驱动绑定（表8 工况化编辑器列结构重建同款规则抽出共用，禁止按物理位置
    猜语义）：材料→materials.name（全局清单）；应力峰值/σMax→
    case.results.stress_peak；剩余系数→case.results.reserve_factor；
    其余（含空表头/OLE 公式占位表头）→keep_literal（行标签，模板原文）。"""
    cols = []
    for ci, ht in enumerate(header_text):
        bind = "keep_literal"
        hl = str(ht).lower()
        if u"材料" in ht:
            bind = "materials.name"
        elif (u"应力峰值" in ht) or (u"σmax" in hl):
            bind = "case.results.stress_peak"
        elif u"剩余系数" in ht:
            bind = "case.results.reserve_factor"
        cols.append({"col": ci, "bind": bind})
    return cols


def _suggest_case_table_slots(tables, loop_range_ids, declared_table_blocks,
                              warns):
    # type: (List[Dict[str, Any]], set, set, List[str]) -> List[Dict[str, Any]]
    """【B1 已落实·修正版】工况表格槽候选（FR-08，advisory 供 D-18 确认）：
    仅"循环范围内 + 未被既有启发式（表7/表8）/图片槽（形态 3）声明 + 非排除集"
    的表块产候选。排除集三重（评审 B1②/B3③）：
    ①declared_table_blocks——已被既有启发式/图片槽命中的表块（htsy 表7 blk_054、
      表8 blk_063、形态 3 表 blk_059 天然排除，防重复声明=零漂移硬前提）；
    ②表头/表文本命中 materials. 全局键语义词的表块（_GLOBAL_TABLE_HINTS，表8 族）；
    ③行组表存在组内行数>1（v_merge 含 continue）——【B3 已落实·选项 a】
      case_scope 槽限定单行组模板（need=组数=矩阵行数，矛盾消解），多行组表
      降级 lint 提示不产声明。
    候选=kind=table + case_scope:true + table_meta（_table_facts 直出）+ columns
    （表头→建议 bind，未识别=keep_literal）+ **不写 grow**（B4 选项 a：引擎
    零消费 grow，旧校验枚举兼容）。其余未声明表块仅出 lint 提示（不生成声明）。
    htsy 预期：产候选=∅。
    【R1-F12/B-27】移除死参数 blocks（全程未消费）。"""
    out = []   # type: List[Dict[str, Any]]
    for t in tables:
        tbl_id = t["block"]
        if tbl_id not in loop_range_ids:
            continue   # 范围外表块：不提示不产候选（D-18 人工添加兜底）
        if tbl_id in declared_table_blocks:
            continue   # 排除集①：既有声明（零漂移硬前提，不出提示）
        joined_text = t.get("text", "")
        header_join = "".join(t["header_text"])
        if any(h in header_join or h in joined_text for h in _GLOBAL_TABLE_HINTS):
            warns.append(u"工况表格槽提示：表块 %s 表头含材料族关键词（materials 族，"
                         u"表8 形），不按逐工况候选处理（需人工确认）" % tbl_id)
            continue   # 排除集②
        if any(v == "continue" for v in (t.get("v_merge") or {}).values()):
            warns.append(u"工况表格槽提示：表块 %s 为多行组模板（组内行数>1），"
                         u"逐工况候选仅支持单行组模板，此表不产候选"
                         u"（需人工确认）" % tbl_id)
            continue   # 排除集③（B3 选项 a lint 硬校验）
        columns = []
        for ci, htxt in enumerate(t["header_text"]):
            bind = "keep_literal"
            for kw, b in _CASE_TABLE_BIND_HINTS:
                if kw in htxt:
                    bind = b
                    break
            columns.append({"col": ci, "bind": bind})
        anchor_match = next((h for h in t["header_text"] if h.strip()),
                            u"") or (joined_text[:12] or u"工况表")
        slot = {
            "kind": "table",
            "anchor": {"match": anchor_match, "element": "table",
                       "expect": "%drows:%dcols(grid)" % (t["rows"], t["cols"])},
            "header_row": 0,
            "header_policy": "keep_clear_highlight",
            "data_rows": [1],
            "case_scope": True,
            "table_meta": {
                "rows": t["rows"], "cols": t["cols"], "header_row": 0,
                # 【FR-08 GUI 同构渲染】表头文字快照（_table_facts 直出；GUI 表格区
                # 表头只读行数据源——模板标题表头不可改）
                "header_texts": [str(h) for h in (t.get("header_text") or [])],
                # 【工况表格原样复刻补丁 2026-11-19】全单元格原文二维数组（逐行逐
                # 物理格，含表头行=cell_texts[0]；GUI 数据行预填模板原文+导出链
                # 空格=自动取值零回归）+ 表头底纹色/网格列宽（GUI 观感近似模板；
                # header_fill=None=模板无底纹→GUI 默认浅灰）
                "cell_texts": [[str(c) for c in row]
                               for row in (t.get("all_text") or [])],
                "header_fill": t.get("header_fill"),
                "col_widths": t.get("col_widths") or [],
                "v_merge": t.get("v_merge") or {},
                "grid_span": t.get("grid_span") or {},
                # 【表格横向合并补丁 2026-11-19】逐行 gridSpan（GUI 表头跨列展开）
                "col_span": t.get("col_span") or {},
            },
            "columns": columns,
            "_note": u"工况表格槽候选（FR-08/B3 选项 a：单行组模板，行数语义="
                     u"矩阵逻辑行数；矩阵格=物理格序两侧同源；不写 grow=B4 选项 a）",
        }
        restart_rows = sorted(set(int(k[1:].split("c")[0])
                                  for k, v in (t.get("v_merge") or {}).items()
                                  if v == "restart"))
        if restart_rows:
            # 单行组模板（排除集③已滤 continue）：行组声明走既有机制
            slot.pop("data_rows")
            slot["row_templates"] = [0, restart_rows[0]]
            slot["row_group"] = {"merge_col": sorted(set(
                int(k.split("c")[1]) for k in (t.get("v_merge") or {}).keys()))[0],
                "restart_row": restart_rows[0]}
        out.append(slot)
        warns.append(u"工况表格槽候选：表块 %s（匹配文字=%r）已产逐工况候选，"
                     u"待人工确认" % (tbl_id, anchor_match))
    return out


def _build_draft_rules(blocks, tables, ole_objects,
                       anchor_records, literal_records, warns,
                       suggest_resolved=None, loop_pre=None,
                       loop_evidence_pre=None):
    # type: (List[Block], List[Dict[str, Any]], List[Dict[str, Any]], List[Dict[str, Any]], List[Dict[str, Any]], List[str], Optional[Dict[str, Dict[str, Any]]], Optional[Dict[str, Any]], Optional[List[Dict[str, Any]]]) -> Tuple[Dict[str, Any], Dict[int, str]]
    """规则层候选草稿（六层结构）+ 跨度处置归类表 {span_idx: category}。
    归类：slot（槽声明命中）/keep（keep_literals）/engine_seq_cache（S5-4）/
    engine_caption（R3-01 循环题注域后子跨度）。
    suggest_resolved：digest 预解析的 字面→建议条目 表（T0a，含伴生覆盖与
    归一化命中结果；None=内置 _SUGGEST_TEXT 兼容）。
    loop_pre/loop_evidence_pre：digest() 主流程已探测的循环声明与证据（⑦ 防御
    检测阶段）——传入则免于本函数内重扫一遍（【R1-F12/B-28】双调收敛；
    None=内部自算，兼容旧调用形态）。【R1-F12/B-27】移除死参数 sections/
    fields/book_marks（全程未消费）。"""
    categories = {}   # type: Dict[int, str]
    slots = []        # type: List[Dict[str, Any]]
    declared_texts = []   # type: List[str]
    if suggest_resolved is None:
        suggest_resolved = _SUGGEST_TEXT
    if loop_pre is not None:
        # 【R1-F12/B-28】复用 digest() ⑦ 阶段探测结果（启发式确定性，两调等价）
        loop = loop_pre
        loop_warns = []
        loop_evidence = loop_evidence_pre if loop_evidence_pre is not None else []
    else:
        loop, loop_warns, loop_evidence = _suggest_loop_chapter(blocks, tables)
    warns.extend(loop_warns)
    range_block_ids = set()
    if loop:
        # 解析模板范围块（供图8/表8 题注域后子跨度归类 engine_caption）
        from_ids = [b.id for b in blocks if b.is_heading
                    and b.heading_text == loop["template_range"]["from_heading"]]
        to_ids = [b.id for b in blocks if b.is_heading
                  and b.heading_text == loop["template_range"]["to_before_heading"]]
        if from_ids and to_ids:
            fi = next(i for i, b in enumerate(blocks) if b.id == from_ids[0])
            ti = next(i for i, b in enumerate(blocks) if b.id == to_ids[0])
            range_block_ids = set(b.id for b in blocks[fi:ti])
    # 1) 文本槽候选（高亮跨度建议命中）
    phrase_occ = {}   # type: Dict[str, int]
    for rec in anchor_records:
        text = rec["text"]
        if rec.get("in_field_result"):
            categories[rec["_i"]] = "engine_seq_cache"
            continue
        if rec["block"] in range_block_ids and rec.get("has_seq_field"):
            # 循环题注段全部高亮子跨度：实例化题注语义隐式承接（R3-01 引擎
            # 职责——域后子跨度工况名改写+整段清高亮，域结构保留；图8/表8 同构）
            categories[rec["_i"]] = "engine_caption"
            continue
        sug = suggest_resolved.get(text)
        if sug is None:
            continue
        if text not in declared_texts:
            slot = {"kind": "text", "anchor": {"match": text,
                                               "occurrence": sug.get("occurrence", 1)},
                    "bind": sug["bind"]}
            if text == u"XXX":
                slot["missing_policy"] = "keep_highlight"
            # 【改版模板适配批 2026-11-19】建议条目 missing_policy 透传
            # （伴生 keep_blank 等；XXX 的 keep_highlight 特判保持在前）
            if sug.get("missing_policy"):
                slot["missing_policy"] = sug["missing_policy"]
            if sug.get("note"):
                slot["_note"] = sug.get("note")
            # 【工况级 manual 槽补丁 2026-11-18】章节归属判定：循环章范围内的
            # per_case 槽=工况级（case_scope=true），manual_fields.* 绑定实例化为
            # 每工况通道 case.texts.<叶>（键形契约=引擎 case.* 前缀逐段下钻
            # cases[case_i-1] 的既有改写机制，消费/供数/校验三侧均已就绪——
            # Ctx.resolve、Collector routeCaseText、tdrrules case.texts.* 模板键；
            # 见 _SUGGEST_TEXT 顶部补丁注释）。按键族判断工况级的口径废除——
            # 本章内 case.load_type 同样按章节归属打标（键族仅作 GUI 旧容器
            # 无标注时的回退口径）；模型级不变量（model_stats.*/单元类型）
            # 不带 per_case=槽声明零漂移，全局单值、GUI 归基础区；循环章外的
            # per_case 锚点不触发（非循环章 manual_fields 保持全局单值口径）。
            # 锚点多处时按首命中记录的章节归属（与 occurrence 1 起锚定同源）。
            if rec["block"] in range_block_ids and sug.get("per_case"):
                slot["case_scope"] = True
                _pb = str(sug["bind"])
                if _pb.startswith("manual_fields."):
                    slot["bind"] = "case.texts." + _pb[len("manual_fields."):]
            slots.append(slot)
            declared_texts.append(text)
        categories[rec["_i"]] = "slot"
    # 1') 非高亮字面槽（XXX 等字面锚点——不在高亮跨度池，D-24②）
    for rec in literal_records:
        if "suggest_bind" not in rec or rec.get("category") is None:
            continue
        sug = suggest_resolved.get(rec["text"])
        if sug is None or rec["text"] in declared_texts:
            continue
        slots.append({
            "kind": "text",
            "anchor": {"match": rec["text"],
                       "occurrence": "all" if rec.get("phrase_total", 1) >= 2 else 1},
            "bind": sug["bind"],
        })
        if rec["text"] == u"XXX":
            slots[-1]["missing_policy"] = "keep_highlight"
            slots[-1]["anchor"]["occurrence"] = "all"
            slots[-1]["_note"] = sug.get("note")
        declared_texts.append(rec["text"])
    # 同字面多处的 occurrence="all"（D-24①：软件名称双处单键；XXX 双处）
    for slot in slots:
        if slot["kind"] != "text":
            continue
        text = slot["anchor"]["match"]
        n = sum(1 for rec in anchor_records
                if rec["text"] == text and not rec.get("in_field_result"))
        if slot["anchor"]["match"] == u"XXX" or text == u"（自动输出软件名称）":
            if n >= 2:
                slot["anchor"]["occurrence"] = "all"
    # 2) 表格槽（表7 计算载荷 / 表8 应力及强度剩余系数；C3-03 行组声明）
    declared_table_blocks = set()   # type: set
    for t in tables:
        header_join = "".join(t["header_text"])
        if u"端面载荷" in header_join:
            declared_table_blocks.add(t["block"])
            slot7 = {
                "kind": "table",
                "anchor": {"match": u"计算载荷", "element": "table",
                           "expect": "%drows:%dcols(grid)" % (t["rows"], t["cols"])},
                "header_row": 0,
                "header_policy": "keep_clear_highlight",
                "data_rows": [1],
                "grid_span": t["grid_span"],
                "columns": [
                    {"col": 0, "bind": "case.name"},
                    {"col": 1, "bind": "case.loads.position"},
                    {"col": 2, "bind": "case.loads.end_load"},
                    {"col": 3, "bind": "case.loads.pressure"},
                    {"col": 4, "bind": "case.loads.temperature"},
                ],
                "grow": "copy_row_template",
                "shrink": "delete_extra_rows",
                "_note": u"表7 计算载荷（T-09 实测列集；端面载荷 gridSpan=2 跨列映射）",
            }
            # 【工况表格槽 case_scope 补丁 2026-11-18】表7 位于循环章且各列绑定
            # case.*（每工况一行载荷）=工况级表格：补 case_scope=true+table_meta
            # （B3 选项 a 单行组限定——无 vMerge continue 方标注；htsy 实测
            # blk_054 rows=2/无 vMerge=符合）。标注后 GUI 工况表格区出逐工况
            # 矩阵编辑面（cases[].tables[计算载荷].rows），引擎矩阵叠加既有链。
            if (t["block"] in range_block_ids
                    and not any(v == "continue"
                                for v in (t.get("v_merge") or {}).values())):
                slot7["case_scope"] = True
                slot7["table_meta"] = {
                    "rows": t["rows"], "cols": t["cols"], "header_row": 0,
                    "header_texts": [str(h) for h in (t.get("header_text") or [])],
                    # 【工况表格原样复刻补丁 2026-11-19】全单元格原文二维数组
                    # （含表头行；GUI 数据行预填模板原文）+ 表头底纹/列宽观感事实
                    "cell_texts": [[str(c) for c in row]
                                   for row in (t.get("all_text") or [])],
                    "header_fill": t.get("header_fill"),
                    "col_widths": t.get("col_widths") or [],
                    "v_merge": t.get("v_merge") or {},
                    "grid_span": t.get("grid_span") or {},
                    # 【表格横向合并补丁 2026-11-19】逐行 gridSpan（GUI 表头跨列展开）
                    "col_span": t.get("col_span") or {},
                }
                slot7["_note"] += (u"；case_scope=true（循环章内单行组+case.* 列绑定，"
                                   u"B3 选项 a，逐工况矩阵语义）")
            elif t["block"] in range_block_ids:
                # 多行组版表7（若模板改形）：不标注+B3 lint 提示（不阻断消化）
                warns.append(u"工况表格槽提示：表块 %s（计算载荷形）为多行组模板"
                             u"（组内行数>1），未按逐工况标注，导出时按各列键名自动取值" % t["block"])
            slots.append(slot7)
            for rec in anchor_records:
                if rec["block"] == t["block"]:
                    categories[rec["_i"]] = "slot"
        elif t["has_ole"] and t.get("v_merge"):
            # 表8：行组模板（C3-03/H-02：r1 restart/r2 continue 材料格竖合并）
            declared_table_blocks.add(t["block"])
            restart_rows = sorted(set(int(k[1:].split("c")[0])
                                      for k, v in t["v_merge"].items() if v == "restart"))
            merge_col = sorted(set(int(k.split("c")[1])
                                   for k, v in t["v_merge"].items()))
            row_templates = [0, restart_rows[0] if restart_rows else 1, restart_rows[0] + 1 if restart_rows else 2]
            # 【表8 工况化 2026-11-19·用户确认语义】表8=每个工况章一份的"应力及
            # 强度剩余系数表"（B1 铁证：已在循环章内）。行=评估点/材料分组（全局
            # 不变，vMerge 行组结构零实例化——组数仍由 materials.name 列表驱动）；
            # 值列=该工况应力峰值（自动采集）+剩余系数（=材料极限÷该工况应力峰值，
            # Collector 逐工况发射，录入>自动，GUI 矩阵格可覆盖）；材料列/材料极限
            # =全局。值列键形=既有 case.{i} 实例改写同形（引擎 Ctx.resolve 下钻
            # cases[case_i-1].results）：
            #   col2 → case.results.stress_peak   （每工况标量，缺项="-"+⚠ C7）
            #   col3 → case.results.reserve_factor（每工况标量，除零/缺边=Collector
            #          computeReserveFactor null+告警→引擎标缺，绝不编造）
            # OLE 格（表头 r0c3）=逐工况原样保留声明（T-22：引擎行组分支自 restart_row
            # 起写值、表头行零触及；循环章克隆天然逐工况复制 OLE）。
            # 【表8 编辑器列结构重建 2026-11-19·用户实测】值列绑定=表头文字关键字
            # 驱动（通用规则、不写死 htsy；禁止按物理位置猜语义）：
            #   表头含"材料"→materials.name（全局材料清单，行组分发）
            #   表头含"应力峰值"或"σMax"→case.results.stress_peak（每工况标量，
            #       缺项="-"+⚠ C7）
            #   表头含"剩余系数"→case.results.reserve_factor（=材料极限÷该工况
            #       应力峰值，除零/缺边=Collector null+告警→引擎标缺，绝不编造）
            #   其余（含空表头/OLE 公式占位表头）→keep_literal（行标签，模板原文）
            # 全部列未命中关键字（异常模板无有效表头文字）→回退既有 4 列位置契约
            # （htsy 实测列集，GUI/引擎两侧同形零漂移）。
            # 【表格槽触发面泛化 2026-11-19】关键字驱动逻辑抽出共用
            # （_stress_table_keyword_columns，无 vMerge 泛化分支同源）
            _t8_columns = _stress_table_keyword_columns(t["header_text"])
            if not any(c["bind"] != "keep_literal" for c in _t8_columns):
                _t8_columns = [
                    {"col": 0, "bind": "keep_literal"},
                    {"col": 1, "bind": "materials.name"},
                    {"col": 2, "bind": "case.results.stress_peak"},
                    {"col": 3, "bind": "case.results.reserve_factor"},
                ]
            # OLE 格（htsy=表头 r0c3 剩余系数格）=逐工况原样保留声明（T-22：引擎
            # 行组分支自 restart_row 起写值、表头行零触及；循环章克隆天然逐工况
            # 复制 OLE）。
            slot8 = {
                "kind": "table",
                "anchor": {"match": u"应力及强度剩余系数", "element": "table",
                           "expect": "%drows:%dcols" % (t["rows"], t["cols"])},
                "header_row": 0,
                "header_policy": "keep_clear_highlight",
                "row_templates": row_templates,
                "row_group": {"merge_col": merge_col[0] if merge_col else 1,
                              "restart_row": restart_rows[0] if restart_rows else 1},
                "columns": _t8_columns,
                "grow": "copy_row_template",
                "shrink": "delete_extra_rows",
                "_note": u"表8 行组模板+vMerge 语义（C3-03）：成组复制/成组删除；"
                         u"材料列=全局（materials.name，行组结构不变）；值列=工况级"
                         u"（case.results.stress_peak/reserve_factor 逐工况通道）；"
                         u"c3 表头内联 OLE 逐工况原样保留（T-22）",
            }
            if t["block"] in range_block_ids:
                # 【表8 工况化 2026-11-19】解除 B3 对表8 的排除（有意契约变更，
                # 基线重录声明见实施记录 §16）：行组结构行（表头/材料行组）不实例化、
                # 值列单元格按 case.{i} 实例化绑定；多行组+OLE 进入工况化实现口径。
                slot8["case_scope"] = True
                slot8["table_meta"] = {
                    "rows": t["rows"], "cols": t["cols"], "header_row": 0,
                    "header_texts": [str(h) for h in (t.get("header_text") or [])],
                    "cell_texts": [[str(c) for c in row]
                                   for row in (t.get("all_text") or [])],
                    "header_fill": t.get("header_fill"),
                    "col_widths": t.get("col_widths") or [],
                    "v_merge": t.get("v_merge") or {},
                    "grid_span": t.get("grid_span") or {},
                    "col_span": t.get("col_span") or {},
                    # 【表8 工况化】OLE 格定位（GUI 编辑器占位提示=编辑禁用面）
                    "ole_cells": t.get("ole_cells") or [],
                }
                slot8["_note"] += (u"；case_scope=true（循环章内，行组结构全局+值列"
                                   u"逐工况实例化，B3 表8 解除口径）")
            else:
                warns.append(u"工况表格槽提示：表块 %s（应力及强度剩余系数形）在"
                             u"循环章范围外，不按逐工况标注（全表共用一份取值）" % t["block"])
            slots.append(slot8)
            for rec in anchor_records:
                if rec["block"] == t["block"]:
                    categories[rec["_i"]] = "slot"
        elif t["has_ole"] or u"剩余系数" in header_join:
            # 【3b 表格槽触发面泛化 2026-11-19（改版模板表5 案例，评估 D-06）】
            # 应力及强度剩余系数形表格不再要求 vMerge：has_ole 或"剩余系数"形
            # 表头即产槽候选。htsy 表8（has_ole+vMerge）仍走上一行组分支=既有
            # 契约零漂移；无 vMerge 表=单行组模板（data_rows=全部数据行，引擎
            # 以首数据行为复制源、其余样本行随区域替换弃用）。保持 B3 case_scope
            # 单行组限定不变——泛化的是"产槽"，case_scope 标注仍按既有口径
            # （循环章范围内才标注）。列绑定=表头关键字驱动（与表8 分支共用
            # _stress_table_keyword_columns，禁止按物理位置猜语义）。
            declared_table_blocks.add(t["block"])
            _t5_columns = _stress_table_keyword_columns(t["header_text"])
            slot5 = {
                "kind": "table",
                "anchor": {"match": u"应力及强度剩余系数", "element": "table",
                           "expect": "%drows:%dcols" % (t["rows"], t["cols"])},
                "header_row": 0,
                "header_policy": "keep_clear_highlight",
                "data_rows": list(range(1, t["rows"])) or [1],
                "columns": _t5_columns,
                "grow": "copy_row_template",
                "shrink": "delete_extra_rows",
                "_note": u"应力及强度剩余系数形表（无 vMerge 泛化，D-06）：单行组"
                         u"模板（data_rows=数据行区，复制源=首数据行）；值列绑定="
                         u"表头关键字驱动（材料/应力峰值/剩余系数），其余 keep_literal",
            }
            if t["block"] in range_block_ids:
                slot5["case_scope"] = True
                slot5["table_meta"] = {
                    "rows": t["rows"], "cols": t["cols"], "header_row": 0,
                    "header_texts": [str(h) for h in (t.get("header_text") or [])],
                    "cell_texts": [[str(c) for c in row]
                                   for row in (t.get("all_text") or [])],
                    "header_fill": t.get("header_fill"),
                    "col_widths": t.get("col_widths") or [],
                    "v_merge": t.get("v_merge") or {},
                    "grid_span": t.get("grid_span") or {},
                    "col_span": t.get("col_span") or {},
                    "ole_cells": t.get("ole_cells") or [],
                }
                slot5["_note"] += (u"；case_scope=true（循环章内单行组+关键字列绑定，"
                                   u"逐工况矩阵语义，B3 单行组限定不变）")
            else:
                warns.append(u"工况表格槽提示：表块 %s（应力及强度剩余系数形，"
                             u"无合并单元格行组）在循环章范围外，不按逐工况标注"
                             u"（全表共用一份取值）" % t["block"])
            slots.append(slot5)
            for rec in anchor_records:
                if rec["block"] == t["block"]:
                    categories[rec["_i"]] = "slot"
    # 3) 图片槽（三形态）
    img_slots, img_warns = _suggest_image_slots(blocks, tables)
    warns.extend(img_warns)
    slots.extend(img_slots)
    img_table_blocks = set()
    for s in img_slots:
        a = s.get("anchor") or {}
        if a.get("match"):
            for rec in anchor_records:
                if rec["text"] == a["match"]:
                    categories[rec["_i"]] = "slot"
        if a.get("table_match"):
            for t in tables:
                if a["table_match"] in (t.get("text") or ""):
                    img_table_blocks.add(t["block"])
    for rec in anchor_records:
        if rec["block"] in img_table_blocks and rec["_i"] not in categories:
            categories[rec["_i"]] = "slot"   # 子题注格跨度=图片槽 caption_cell 承接
    # 3') 工况表格槽候选（FR-08；B1 修正版/B3 选项 a：仅"循环范围内+未被既有
    # 启发式/图片槽声明+非排除集"表块产候选，htsy 全部表块落排除集=产候选 ∅）
    slots.extend(_suggest_case_table_slots(
        tables, range_block_ids,
        declared_table_blocks | img_table_blocks, warns))
    # 4) 条件措辞槽（C3-07 执行序=句内槽先于整句槽；CC-01：按扫描结果生成——
    # 仅当锚点前缀在块文本中唯一命中时才产出候选，任意不含该句式的模板不再
    # 生成"引擎必拒载"的死槽（提炼产物可独立运行，FR-12/E5）；命中多块=登记
    # warn 交人工确认，绝不静默丢弃定位信息）
    cond_prefix = u"通过有限元计算分析"
    cond_pool = [b for b in blocks if b.text.strip().startswith(cond_prefix)]
    if len(cond_pool) == 1:
        slots.append({
            "kind": "conditional_text",
            "anchor": {"match_prefix": cond_prefix},
            "bind": "conclusion.verdict",
            "branches": [
                {"when": "reserve_factor_min >= 1.0", "use": "conclusion.pass"},
                {"when": "reserve_factor_min < 1.0", "use": "conclusion.fail"},
            ],
            "default_branch": {"use": "missing_text"},
            "missing_text": u"（计算结果待补充）",
            "_note": u"C7/D-4：判定键 null→整句替换为槽级缺省文案；分支文案支持"
                     u" {manual_fields.project_subject} 全限定键引用（H-14/C12-Q-01，"
                     u"裸键引用=校验期条目级错误）；句内 XXX 槽先于本槽执行（C3-07）",
        })
    elif len(cond_pool) > 1:
        warns.append(u"结论句前缀 %r 命中 %d 处（须唯一），未生成条件措辞槽候选"
                     u"（需人工确认）" % (cond_prefix, len(cond_pool)))
    # 5) OLE 处置声明（C8 首期仅 preserve）
    for o in ole_objects:
        slots.append({
            "kind": "ole",
            "anchor": {"ole_prog_id": o["prog_id"], "occurrence": o.get("occurrence", 1)},
            "policy": "preserve",
            "_note": u"实测位置=表8 表头 r0c3 剩余系数格内联（T-12③）；"
                     u"清高亮/表头声明不触及对象 run（T-22 互斥）",
        })
    # 6) keep_literals：未归类的高亮文本跨度（原样保留+清高亮）
    keep_literals = []
    for rec in anchor_records:
        if rec["_i"] in categories:
            continue
        keep_literals.append({
            "anchor": {"match": rec["text"], "block": rec["block"]},
            "reason": u"题注域前/域外标签字面（hl_%03d），原样保留+清高亮" % rec["_i"],
        })
        categories[rec["_i"]] = "keep"
    # L1 数据字典（03 §4.3 对照表键集）
    data_dictionary = {
        "model_stats.software_name": "string",
        "model_stats.node_count": "int",
        "model_stats.element_count": "int",
        "manual_fields.element_type": "string",
        "manual_fields.constraint_desc": "string",
        "manual_fields.load_case_desc": "string",
        "manual_fields.load_type": "string",
        "manual_fields.calc_method": "string",
        "manual_fields.project_subject": "string",
        # 【向导校验字典补键 2026-11-19】改版模板伴生新键显式登记（与 GUI
        # mStrengthReportConfig 绑定键人话字典同源收敛；下方按槽产出登记为
        # 兜底，此处显式列出=键清单一眼可核，杜绝伴生表改键漏登记再犯）
        "manual_fields.prepost_software_name": "string",
        "manual_fields.solver_software_name": "string",
        "meta.title": "string",
        "meta.author": "string",
        "meta.company": "string",
        "meta.date": "string",
        "meta.calc_file": "string",
        "case.seq": "int",
        "case.name": "string",
        "case.load_type": "string",
        "case.loads.*": "object",
        "case.loads.position": "string",
        "case.loads.end_load": "string",
        "case.loads.pressure": "string",
        "case.loads.temperature": "string",
        "case.results.*": "object",
        "case.results.stress_peak": "number",
        "case.results.displacement_max": "number",
        "case.results.buckling_mode": "string",
        "case.results.reserve_factor": "number",
        "materials.name": "string",
        "materials.allowable_stress": "number",
        "materials.max_stress": "number",
        "materials.reserve_factor": "number",
        "image.mesh.path": "string",
        "image.boundary.path": "string",
        # 【Q1 语义修订：动态子图】形态3 四格槽合并为单一动态子图槽 figs
        "image.figs.path": "string",
        "conclusion.verdict": "number",
    }
    # 【S3 已落实】工况数据字典模板键（tdrrules _dict_has_case_path :628-639
    # 前缀覆盖——bind 须用 case.texts.<叶>/case.tables.<锚点> 形态，杜绝
    # "case.desc" 类未登记键自产死槽）；【Q1】形态 2 多锚产出的
    # image.<key>_a.path 等派生键按产出槽补登记。
    data_dictionary["case.texts.*"] = "object"
    data_dictionary["case.tables.*"] = "object"
    for s in slots:
        b = str(s.get("bind", ""))
        if b.startswith("image.") and b not in data_dictionary:
            data_dictionary[b] = "string"
    # 【改版模板适配批 2026-11-19】建议表新键按槽产出登记（manual_fields./
    # model_stats. 字面键——htsy 既有槽键均已登记=数据字典零 diff；伴生新键
    # prepost/solver_software_name 容器校验放行的数据源）
    for s in slots:
        b = str(s.get("bind", ""))
        if (b.startswith("manual_fields.") or b.startswith("model_stats.")) \
                and b not in data_dictionary:
            data_dictionary[b] = "string"
    rules = {
        "meta": {
            "format_version": tdrrules.RULES_FORMAT_VERSION,
            "template_id": "",
            "display_name": "",
            "highlight_contract": "all-must-declared",
            "_scan_scope": u"word/document.xml body 主文档流（C3-08/H-08）",
        },
        "data_dictionary": data_dictionary,
        "slots": slots,
        "loop_chapters": [loop] if loop else [],
        "keep_literals": keep_literals,
        "fidelity": {
            "baseline": "assets_as_extracted",
            "untouched_parts": "byte_identical",
            "allowed_transforms": [
                "placeholder_replace", "highlight_clear", "table_grow_shrink",
                "loop_instantiate", "image_insert", "heading_renumber",
                "bookmark_rewire", "ole_preserve", "toc_dirty_mark",
                "conditional_render",
            ],
            "section_header_footer": "keep_references",
        },
        "exception_policy": {
            "missing_data": "dash_and_warn",
            "missing_text": "-",
            "broken_template": "degrade_and_warn",
            "oversize_image": "fit_and_warn",
            "_note": u"整句措辞槽缺省=整句替换槽级 missing_text（如（计算结果待补充））；"
                     u"标缺统一半角 -（与模板全角 — 专义区分，D-05）",
        },
    }
    return rules, categories


# ---------------------------------------------------------------------------
# 主消化流程
# ---------------------------------------------------------------------------

def digest(src_docx_path, out_dir, suggest_path=None):
    # type: (str, str, Optional[str]) -> Dict[str, Any]
    """主入口（FR-11/12）：返回消化报告 dict；容器落盘 <out_dir>/<template_id>.rtdoc；
    报告落盘 <out_dir>/<template_id>_digest_report.json/.txt。
    第一步=⓪ E6 前置校验（失败抛 DigestBlocked，不产出任何文件）。
    REF-01：占用探测为读试开口径——可读但有写锁/只读属性时照常消化，
    消化报告 warnings 追加编辑中提示。
    suggest_path：T0a 建议表伴生文件显式路径（None=同名 .suggest.jsonc
    自动发现，无伴生=内置表；装载来源与哈希写入 manifest/report 溯源）。"""
    z, src_write_locked = verify_input(src_docx_path)   # ⓪ E6
    try:
        # 输入上限体检（S5-3/CA-05/CA-08：零解压中央目录预检——parts/单件/
        # 总体积/解压比率 max_ratio 首次真实生效——先于任何解压发生，zip 炸弹
        # 不再先撑爆内存才被拒绝）
        tdroox.zip_preflight_z(z, INPUT_LIMITS)
        # 限量流式读取（CC-14：坏 CRC 等读取失败→可读 DigestBlocked 文案，
        # 不再裸 traceback；rc 与零产出硬性面不变）
        try:
            pkg = tdroox.read_package_z_limited(z, INPUT_LIMITS)
        except tdroox.PackageLimitError as e:
            raise DigestBlocked(u"%s" % e)
        except Exception as e:
            raise DigestBlocked(u"文件损坏或非 docx 格式（部件读取失败）：%s" % e)
    finally:
        z.close()

    warns = []   # type: List[str]
    if src_write_locked:
        # REF-01（C15）：共享可读但存在写锁/只读属性——不阻断，提示按磁盘
        # 最近保存版本消化（作为首条 warn 进入消化报告 json/txt 正文）
        warns.append(u"源文件可能正在 Word 中编辑，本次按最近一次保存到磁盘的"
                     u"版本消化（不含未保存修改），建议先保存并关闭以确保基线正确")
    doc = pkg["word/document.xml"].decode("utf-8")
    # DX-08：digest 阶段进度提示（此前全程静默，大 docx 长时间无响应感）
    sys.stdout.write(u"[digest] 消化中：解析正文/切块/高亮归并/规则草稿生成…\n")
    sys.stdout.flush()
    body_m = re.search(r"<w:body>(.*)</w:body>", doc, re.S)
    if body_m is None:
        raise DigestBlocked(u"document.xml 无 body（结构性损坏，E5 提炼期阻断）")
    body = body_m.group(1)

    # ② 切块 + 章节二级索引
    # 【3a 章标题样式自适应 2026-11-19】styles.xml styleId→outlineLvl 直读
    # （章级=0/子节=1 兜底面；样式直声明口径——basedOn 继承不展开，htsy/
    # 改版模板实测 outlineLvl 均为样式直声明）
    style_outline = {}   # type: Dict[str, int]
    _styles_xml = pkg.get("word/styles.xml")
    if _styles_xml:
        for _sm in re.finditer(r'<w:style [^>]*w:styleId="([^"]+)"[^>]*>(.*?)</w:style>',
                               _styles_xml.decode("utf-8"), re.S):
            _ol = re.search(r'<w:outlineLvl w:val="(\d+)"', _sm.group(2))
            if _ol:
                style_outline[_sm.group(1)] = int(_ol.group(1))
    blocks, merge_warns = split_blocks(body, style_outline)
    warns.extend(merge_warns)

    # 块序/表格事实
    tables = []   # type: List[Dict[str, Any]]
    for order, blk in enumerate(blocks):
        if blk.kind == "table":
            tf = _table_facts(blk)
            tf["order"] = order
            tables.append(tf)

    # sections（版心参数，3 节结构 FR-33）
    sections = []
    for sm in re.finditer(r"<w:sectPr[^>]*>.*?</w:sectPr>", doc, re.S):
        s = sm.group(0)
        pgsz = re.search(r"<w:pgSz[^>]*/>", s)
        pgmar = re.search(r"<w:pgMar[^>]*/>", s)
        wv = re.search(r'w:w="(\d+)"', pgsz.group(0)) if pgsz else None
        hv = re.search(r'w:h="(\d+)"', pgsz.group(0)) if pgsz else None
        mar = [int(x) for x in re.findall(r'w:(?:top|right|bottom|left)="(\d+)"', pgmar.group(0))] if pgmar else []
        sections.append({
            "sect_width": int(wv.group(1)) if wv else 0,
            "sect_height": int(hv.group(1)) if hv else 0,
            "margins": mar,
        })

    # ⑥ 域清单/书签清单/OLE（R5/H-10/H-11）
    fld_entries = []   # type: List[Dict[str, Any]]
    for order, blk in enumerate(blocks):
        xml = blk.xml()
        for im in re.finditer(r'<w:instrText[^>]*>([^<]*)</w:instrText>', xml):
            instr = im.group(1).strip()
            ftype = ("TOC" if instr.startswith("TOC")
                     else "PAGEREF" if instr.startswith("PAGEREF")
                     else "SEQ" if instr.startswith("SEQ")
                     else "REF" if instr.startswith("REF")
                     else "PAGE" if instr.startswith("PAGE")
                     else "NUMPAGES" if instr.startswith("NUMPAGES") else instr.split(" ")[0])
            fld_entries.append({"type": ftype, "instr": instr,
                                "block": blk.id, "order": order})
    # PAGEREF 死条目登记（H-10：目标书签缺失=已知残留，刷新自愈）
    bm_names = set()
    book_marks = []   # type: List[Dict[str, Any]]
    for order, blk in enumerate(blocks):
        for bmm in re.finditer(r'<w:bookmarkStart w:id="(\d+)" w:name="([^"]+)"', blk.xml()):
            book_marks.append({"id": bmm.group(1), "name": bmm.group(2),
                               "block": blk.id, "order": order,
                               "cursor_bookmark": bmm.group(2) == "_GoBack"})
            bm_names.add(bmm.group(2))
    dead_pageref = []
    for f in fld_entries:
        if f["type"] == "PAGEREF":
            target = f["instr"].split()[1] if len(f["instr"].split()) > 1 else ""
            if target and target not in bm_names:
                dead_pageref.append({"instr": f["instr"], "block": f["block"],
                                     "note": u"PAGEREF 目标书签不存在（TOC 缓存死条目，"
                                             u"F9 刷新自愈——已知残留，非引擎缺陷，H-10/C3-08）"})
    ole_objects = []
    ole_occ = 0
    for order, blk in enumerate(blocks):
        for om in re.finditer(r'ProgID="([^"]+)"', blk.xml()):
            ole_occ += 1
            ole_objects.append({"prog_id": om.group(1), "block": blk.id,
                                "occurrence": ole_occ})

    # ③ 跨 run 高亮归并 + ③' 域存在性标注（题注段 has_seq_field 供归类）
    anchor_records = []   # type: List[Dict[str, Any]]
    hl_text_runs = 0
    hl_empty_runs = 0
    hl_field_runs = 0     # 域字符/instrText 自身高亮 run（H-01：题注域体高亮）
    hl_para_marks = 0
    hl_break_runs = 0     # CA-04②：含 br/tab 的高亮文本 run（不入跨度）
    for order, blk in enumerate(blocks):
        stat = scan_block_spans(blk)
        hl_empty_runs += stat["hl_empty_runs"]
        hl_para_marks += stat["hl_para_marks"]
        hl_field_runs += stat["hl_field_runs"]
        hl_break_runs += stat.get("hl_break_runs", 0)
        blk_has_seq = "SEQ" in blk.xml()
        for sp in stat["spans"]:
            hl_text_runs += (sp["run_range"][1] - sp["run_range"][0] + 1)
            anchor_records.append({
                "_i": len(anchor_records),
                "block": blk.id, "text": sp["text"], "run_range": sp["run_range"],
                "in_field": sp["in_field"], "in_field_result": sp["in_field_result"],
                "cell": sp["cell"], "has_seq_field": blk_has_seq,
                "chapter": blk.chapter, "is_highlight_span": True,
            })
    # occurrence 编号（同字面按文档序 1 起）
    phrase_count = {}   # type: Dict[str, int]
    for rec in anchor_records:
        t = rec["text"]
        phrase_count[t] = phrase_count.get(t, 0) + 1
        rec["occurrence"] = phrase_count[t]
        rec["id"] = "hl_%03d" % rec["_i"]
    unique_phrases = len(phrase_count)
    # 高亮会计学（128 = 文本 run + 域字符 run + 空 w:t run + 段落标记；03 §0；
    # CA-04②：br/tab 高亮文本 run 单列，保证 accounted=总数恒成立）
    hl_total = sum(len(re.findall(r'w:highlight[^>]*w:val="yellow"', b.xml()))
                   for b in blocks)
    accounted = (hl_text_runs + hl_empty_runs + hl_field_runs + hl_para_marks
                 + hl_break_runs)

    # 非高亮字面锚点（XXX 等槽匹配所需的字面索引；来源=处置字面报告检测）
    literal_records = _detect_literals(blocks, warns)

    # T0a 建议表装载（伴生覆盖内置）+ 唯一字面建议预解析（归一化命中
    # WARNING 每字面只记一次）；T0b 锚点质量 lint（WARNING 不阻断）
    suggest_table, suggest_meta = _load_suggest_table(
        src_docx_path, suggest_path, warns)
    suggest_resolved = {}   # type: Dict[str, Dict[str, Any]]
    lint_seen = set()
    for t in list(phrase_count.keys()) + [r["text"] for r in literal_records
                                          if str(r.get("id", "")).startswith("lit_")]:
        if t not in suggest_resolved:
            suggest_resolved[t] = _suggest_lookup(suggest_table, t, warns)
        reason = _lint_anchor_text(t)
        if reason and t not in lint_seen:
            lint_seen.add(t)
            if t in suggest_table:
                # 【R1-F10/B-17】字面精确命中内置/伴生建议表条目（"（）"/"XXX"为
                # 刻意提供的占位建议约定）——lint 降级：不再逐次消化向 warns 刷
                # 常驻重复 WARNING（查表命中=设计约定非措辞疏漏），仅控制台提示
                sys.stdout.write(u"[digest] 锚点字面质量提示（T0b lint 降级，建议表已含"
                                 u"该占位约定条目）：%r %s\n" % (t, reason))
                sys.stdout.flush()
            else:
                warns.append(u"匹配文字质量提示（不阻断）：%r %s"
                             u"——建议模板作者修正措辞后重新消化" % (t, reason))

    # ⑦ 防御检测：B6 跨章 REF / C-11 循环块 w:pict / S5-1 特性清单
    loop, _lw, loop_evidence = _suggest_loop_chapter(blocks, tables)
    range_block_ids = set()
    if loop:
        fids = [b.id for b in blocks if b.heading_text == loop["template_range"]["from_heading"]]
        tids = [b.id for b in blocks if b.heading_text == loop["template_range"]["to_before_heading"]]
        if fids and tids:
            fi = next(i for i, b in enumerate(blocks) if b.id == fids[0])
            ti = next(i for i, b in enumerate(blocks) if b.id == tids[0])
            range_block_ids = set(b.id for b in blocks[fi:ti])
    ref_errors = []
    for f in fld_entries:
        if f["type"] != "REF":
            continue
        target = f["instr"].split()[1] if len(f["instr"].split()) > 1 else ""
        tgt = next((b for b in book_marks if b["name"] == target), None)
        if tgt is None:
            continue
        src_blk = next((b for b in blocks if b.id == f["block"]), None)
        tgt_blk = next((b for b in blocks if b.id == tgt["block"]), None)
        if src_blk and tgt_blk and src_blk.chapter != tgt_blk.chapter \
                and tgt["block"] in range_block_ids:
            ref_errors.append({"instr": f["instr"], "block": f["block"],
                               "reason": u"REF 跨章且目标在循环模板块内（B6：实例化后"
                                         u"章外 REF 悬空风险，需人工确认）"})
    for bid in sorted(range_block_ids):
        b = next((x for x in blocks if x.id == bid), None)
        if b is not None and "<w:pict" in b.xml():
            warns.append(u"循环章模板块 %s 含图片（图片会随各章实例化，需人工确认）" % bid)
    feature_warns = _feature_scan(doc, blocks)
    warns.extend(feature_warns)

    # 页眉页脚/脚注/尾注高亮扫描（H-08/C3-04：warn 项登记；CC-20：补 endnotes.xml）
    hf_warns = []
    for n in sorted(pkg.keys()):
        if re.match(r"word/(header|footer)\d+\.xml$", n) \
                or n in ("word/footnotes.xml", "word/endnotes.xml"):
            x = pkg[n].decode("utf-8")
            hln = len(re.findall(r'w:highlight[^>]*w:val="yellow"', x))
            if hln:
                hf_warns.append(u"%s 含 %d 处高亮（在正文扫描范围之外——"
                                u"页眉页脚里的占位不会被自动填写，需人工处理）" % (n, hln))
            txt = tdroox.fragment_text(x)
            for lit in (u"共  35  页", u"XXX", u"0-0JW"):
                if lit in txt:
                    hf_warns.append(u"%s 含残留文字 %r（本版不改写页眉页脚，"
                                    u"已登记并建议模板提供方修订）" % (n, lit))
    warns.extend(hf_warns)

    # ⑧ 规则层候选草稿（【R1-F12/B-28】loop/loop_evidence 由上方 ⑦ 探测结果
    # 透传——_build_draft_rules 内不再重扫一遍）
    draft, categories = _build_draft_rules(blocks, tables, ole_objects,
                                           anchor_records,
                                           literal_records, warns,
                                           suggest_resolved,
                                           loop, loop_evidence)
    template_id = re.sub(r"[^0-9A-Za-z\-_]+", "-", os.path.splitext(
        os.path.basename(src_docx_path))[0]).strip("-").lower() or "template"
    draft["meta"]["template_id"] = template_id
    draft["meta"]["display_name"] = os.path.splitext(os.path.basename(src_docx_path))[0]

    # 建议键名命中率/类型判别口径（FR-11 分母=唯一短语，C3-01；T0a：
    # 分子按字面精确命中口径统计——归一化命中不进 suggest_hits，仅新增
    # suggest 字段，保证无伴生时统计与改前一致）。
    # 【R1-F10/B-18】删除"图/表"硬编码白名单（T0a 归一化查找落地前的临时口径
    # 残留：表内并无"图"/"表"条目，且 lint 将其判为劣锚——统计与 lint 口径矛盾）
    suggest_hits = sum(1 for t in phrase_count if t in suggest_table)

    # index.json（锚点/表格/节/域/书签/字面）
    anchors_out = []
    for rec in anchor_records:
        anchors_out.append({
            "id": rec["id"], "block": rec["block"], "text": rec["text"],
            "run_range": rec["run_range"], "occurrence": rec["occurrence"],
            "phrase_total": phrase_count[rec["text"]],
            "in_field": rec["in_field"], "in_field_result": rec["in_field_result"],
            "cell": rec["cell"], "has_seq_field": rec["has_seq_field"],
            "chapter": rec["chapter"], "is_highlight_span": True,
            "managed": categories.get(rec["_i"], "undeclared"),
            "suggest_bind": (suggest_resolved.get(rec["text"], {}) or {}).get("bind"),
        })
    for rec in literal_records:
        if "id" not in rec:
            continue   # 处置报告条目（非锚点索引项），已在 literal_report 输出
        anchors_out.append({
            "id": rec["id"], "block": rec["block"], "text": rec["text"],
            "run_range": [], "occurrence": rec["occurrence"],
            "phrase_total": rec["phrase_total"], "in_field": False,
            "in_field_result": False, "cell": "", "has_seq_field": False,
            "chapter": rec["chapter"], "is_highlight_span": False,
            "managed": "literal_anchor", "suggest_bind": rec.get("suggest_bind"),
        })
    blocks_out = [{
        "id": b.id, "kind": b.kind, "style": b.style,
        "is_heading": b.is_heading, "is_subsection": b.is_subsection,
        "heading": b.heading_text or None, "chapter": b.chapter,
        "text": b.text,
    } for b in blocks]
    index = {
        "blocks": blocks_out,
        "anchors": anchors_out,
        "tables": [{k: v for k, v in t.items() if k != "all_text"} for t in tables],
        "sections": sections,
        "fields": {"fld": fld_entries, "bookmarks": book_marks,
                   "ole_objects": ole_objects, "dead_pageref": dead_pageref,
                   "ref_cross_chapter": ref_errors},
    }

    # 规则草稿三层校验自检（digest 自检：草稿必须可过校验，否则报 warn）
    errors = tdrrules.validate_rules(draft, index)
    for e in errors:
        warns.append(u"规则草稿自检发现问题：%s" % str(e))

    # 【FR-04/R1-F6】废弃章内未声明高亮跨度披露（消化期可见）：实拷贝工况章的
    # 伴生高亮跨度经 tdrrules.check_highlight_coverage 的 dead 章豁免不再阻断
    # 校验（防 FR-04 主场景导出不可达），但须在此 WARNING 提示模板作者删除
    # 复制出的多余工况章（口径同源：dead_chapter_highlight_spans）
    dead_spans = tdrrules.dead_chapter_highlight_spans(draft, index)
    if dead_spans:
        ids = u"、".join(str(a.get("id", "?")) for a in dead_spans[:6])
        warns.append(
            u"废弃章内含 %d 处未声明高亮跨度（%s%s）：这些章已判废弃（工况N 模式/"
            u"空体章），整章不参与导出，高亮覆盖校验对其豁免（不阻断导出）；"
            u"建议删除模板中复制出的多余工况章"
            % (len(dead_spans), ids, u"…" if len(dead_spans) > 6 else u""))

    # manifest（30 部件去向对账表，T-01/C-01/D-21）
    parts_table = []
    for n in sorted(pkg.keys()):
        entry = {"source_part": n}
        if n == "word/document.xml":
            entry["store"] = "assets/content/blocks"
            entry["disposition"] = "content_blocks"
        elif n in ("[Content_Types].xml",):
            entry["store"] = "manifest:content_types"
            entry["disposition"] = "engine_rebuild"
        elif n == "_rels/.rels":
            entry["store"] = "manifest:package_rels"
            entry["disposition"] = "engine_rebuild"
        else:
            store = asset_store_name(n)
            if store is None:
                entry["store"] = ""
                entry["disposition"] = "explicit_dropped"
                entry["reason"] = u"未匹配资产映射（人工确认）"
            else:
                entry["store"] = store
                entry["disposition"] = "asset"
        entry["sha1"] = sha1_bytes(pkg[n])
        parts_table.append(entry)
    dispositioned = sum(1 for p in parts_table if p.get("disposition"))
    if dispositioned != len(parts_table):
        warns.append(u"manifest 对账：%d/%d 部件有去向（存在未登记部件，消化不完整）"
                     % (dispositioned, len(parts_table)))

    template_id_final = draft["meta"]["template_id"]
    with open(src_docx_path, "rb") as _sf:   # CA-14：句柄显式关闭（with 形态）
        _src_bytes = _sf.read()
    manifest = {
        "format_version": tdrrules.FORMAT_VERSION,
        "rules_format_version": tdrrules.RULES_FORMAT_VERSION,
        "template_id": template_id_final,
        "display_name": draft["meta"]["display_name"],
        "created": _now(),
        "source_docx": {"name": os.path.basename(src_docx_path),
                        "sha1": sha1_bytes(_src_bytes),
                        "parts": len(pkg)},
        "parts": parts_table,
        "blocks": {"count": len(blocks), "index": "assets/content/index.json"},
        "content_types": pkg["[Content_Types].xml"].decode("utf-8"),
        "package_rels": pkg["_rels/.rels"].decode("utf-8"),
        "document_xml_prefix": doc[:body_m.start()],
        "document_xml_suffix": doc[body_m.end():],
        "_wrapper_note": u"document.xml 壳（根标签命名空间+文尾）——引擎按块序重组 body 后"
                         u"经 M5 重建 document.xml（命名空间补齐基底）",
        "input_limits": dict(INPUT_LIMITS),
        # 【O4/B4】工况感知专项 schema 扩展标注（figure_no/sub_index/table_meta/
        # case_scope 附加字段+数据字典模板键；不参与校验，仅溯源——附加字段
        # 免升版论证见 03 §2.6-O4，不新增 grow 枚举）
        "schema_ext": "case_aware_v1",
        "_schema_ext_note": u"工况感知专项附加字段标注（case_aware_v1）：旧引擎/旧 "
                            u"GUI 读新容器=忽略无害，无需 FORMAT_VERSION 升版",
        "suggest_table": dict(suggest_meta),
        "_suggest_table_note": u"T0a 溯源：digest 所用建议键名表来源与伴生文件哈希"
                               u"（source=builtin/companion；伴生逐条覆盖内置），"
                               u"仅溯源，运行时不消费",
        "_source_sha1_note": u"仅溯源与重消化比对（R11），运行时不校验源 docx",
    }
    # CC-09：manifest 自身完整性锚——对"除锚外字段的规范化 JSON（sort_keys
    # 紧凑形态）"计算 SHA1 存入 manifest_sha1；引擎 M1 重算比对（篡改
    # content_types/上限等字段=完整性失败拒载）。旧格式容器无锚=引擎向后兼容跳过。
    manifest["manifest_sha1"] = sha1_bytes(json.dumps(
        dict((k, v) for k, v in manifest.items() if k != "manifest_sha1"),
        ensure_ascii=False, sort_keys=True).encode("utf-8"))

    # 容器落盘（zip：manifest+rules+assets+content blocks）
    container_path = os.path.join(out_dir, template_id_final + ".rtdoc")
    store = {}   # type: Dict[str, bytes]
    store["manifest.json"] = json.dumps(manifest, ensure_ascii=False,
                                        indent=1, sort_keys=True).encode("utf-8")
    store["rules/rules.json"] = _dump_rules_json(draft)
    for n, data in pkg.items():
        if n == "word/document.xml":
            continue
        st = asset_store_name(n)
        if st:
            store[st] = data
    for bi, blk in enumerate(blocks):
        store["assets/content/blk_%03d.xml" % bi] = blk.xml().encode("utf-8")
    store["assets/content/index.json"] = json.dumps(
        index, ensure_ascii=False, indent=1, sort_keys=True).encode("utf-8")
    if not os.path.isdir(out_dir):
        os.makedirs(out_dir)
    # DX-08：写盘阶段提示
    sys.stdout.write(u"[digest] 消化中：写容器与报告…\n")
    sys.stdout.flush()
    tdroox.write_package(store, container_path)

    # 消化报告（FR-11：候选清单+统计+字面报告+warn 汇总；RC-10：口径版本+自说明头）
    report = {
        "template_id": template_id_final,
        "container": os.path.abspath(container_path),
        "format_version": tdrrules.RULES_FORMAT_VERSION,
        "_note": u"消化报告（digest 自动生成，不应手改）：candidates=候选占位清单"
                 u"（人工确认），literal_report=非高亮需处置字面报告，"
                 u"warnings=特性与残留登记（warn 明细在 txt 尾节）",
        "stats": {
            "source_parts": len(pkg),
            "parts_dispositioned": dispositioned,
            "blocks": len(blocks),
            "chapters": max((b.chapter for b in blocks), default=0),
            "tables": len(tables),
            "sections": len(sections),
            "fields_fldchar_begin": len(re.findall(
                r'<w:fldChar w:fldCharType="begin"', doc)),
            "fields_instrtext": len(fld_entries),
            "bookmarks": len(book_marks),
            "cursor_bookmarks": len([b for b in book_marks if b["cursor_bookmark"]]),
            "ole_objects": len(ole_objects),
            "highlights_total_in_blocks": hl_total,
            "highlight_accounting": {
                "text_runs_in_spans": hl_text_runs,
                "field_char_runs": hl_field_runs,
                "empty_wt_runs": hl_empty_runs,
                "para_marks": hl_para_marks,
                "break_excluded_runs": hl_break_runs,
                "accounted": accounted,
                "formula": u"128 = 91 含文字（其中 2 处纯空白）+ 16 域字符 + "
                           u"1 空文本 + 20 段落标记（括号内 89+19+20 为把纯空白"
                           u"视作空文本的另一算法，两种算法结果等价；"
                           u"含换行/制表符的高亮文字单独统计，不计入本式）",
            },
            "highlight_spans": len(anchor_records),
            "unique_phrases": unique_phrases,
            "span_count_note": u"C3-01 口径：33 跨度/29 唯一短语为评审预估，"
                               u"以本首跑实测回填为准（S5 digest 首跑实测）",
            "suggest_hits": suggest_hits,
            "suggest_rate": round(suggest_hits / float(unique_phrases), 4) if unique_phrases else 0.0,
            "candidates_for_confirm": sum(
                1 for a in anchors_out if a["is_highlight_span"]
                and not a["in_field_result"] and a["managed"] not in
                ("engine_caption", "keep") and a["suggest_bind"] is None),
            "engine_managed": sum(1 for a in anchors_out
                                  if a.get("managed") in ("engine_seq_cache", "engine_caption")),
        },
        "candidates": [
            {k: a[k] for k in ("id", "block", "text", "occurrence", "phrase_total",
                               "in_field", "in_field_result", "managed", "suggest_bind",
                               "chapter")}
            for a in anchors_out if a["is_highlight_span"]
        ],
        "literal_report": literal_records,
        # 【O1/B1】循环范围探测依据（仅入报告不入 rules——防引擎侧未知键消费歧义；
        # D-18 展示数据源；B1 白名单断言允许的报告侧新增字段）
        "loop_detect_evidence": loop_evidence,
        # 【S6/FR-11】图片槽 figure_no 逐槽命中表（htsy 实跑门核对数据源：
        # 预期 mesh=图6/boundary=图7/形态 3 四格=图8 a~d）
        "figure_report": [
            {"bind": s.get("bind"),
             "figure_no": str(s.get("figure_no") or ""),
             "sub_index": str(s.get("sub_index") or "")}
            for s in draft["slots"] if s.get("kind") == "image"
        ],
        "fields_dead_pageref": dead_pageref,
        "ref_cross_chapter": ref_errors,
        "suggest_table": dict(suggest_meta),
        "warnings": warns,
    }
    report_path = os.path.join(out_dir, template_id_final + "_digest_report.json")
    with io.open(report_path, "w", encoding="utf-8") as f:
        f.write(json.dumps(report, ensure_ascii=False, indent=1, sort_keys=True))
    with io.open(os.path.join(out_dir, template_id_final + "_digest_report.txt"),
                 "w", encoding="utf-8") as f:
        f.write(_render_report_text(report))
    return report


def _detect_literals(blocks, warns):
    # type: (List[Block], List[str]) -> List[Dict[str, Any]]
    """非高亮字面锚点索引（槽匹配所需）+ 非高亮需处置字面报告六项（D-10/D-24）：
    ①死子节候选 ②空段落图片位 ③措辞候选 ④第 5 章静态枚举 ⑤空浮动 VML
    文本框 ⑥页眉页脚/封面残留字面。"""
    literal_records = []   # type: List[Dict[str, Any]]
    report = []            # type: List[Dict[str, Any]]
    # XXX 字面（封面标题表+结论句，D-24②：未录入=保留原文）
    occ = 0
    total = 0
    for b in blocks:
        total += b.text.count(u"XXX")
    for b in blocks:
        for m in re.finditer(u"XXX", b.text):
            occ += 1
            literal_records.append({
                "id": "lit_%03d" % len(literal_records), "block": b.id,
                "text": u"XXX", "occurrence": occ, "phrase_total": total,
                "chapter": b.chapter, "suggest_bind": "manual_fields.project_subject",
                "category": u"非高亮字面（D-24②）：文本槽 occurrence=all 绑 project_subject",
            })
    # ① 死子节候选：子节标题 + 体≈"（同上）/同上"
    for i, b in enumerate(blocks):
        if not b.is_subsection:
            continue
        body_texts = []
        for nb in blocks[i + 1:]:
            if nb.is_subsection or nb.is_heading:
                break
            body_texts.append(nb.text.strip())
        joined = "".join(body_texts)
        if joined and joined.replace(u"（同上）", "").replace(u"同上", "").strip() == "":
            report.append({"item": u"疑似废弃小节候选", "block": b.id,
                           "text": b.heading_text + u" / " + joined,
                           "suggest": u"该小节在导出时会被整节剔除（循环章小节剔除设置，请确认）"})
    # ② 空段落图片位（题注"图N"前的纯空段；排除含图/VML/高亮）
    for i, b in enumerate(blocks):
        if b.kind != "para" or not re.match(r"^图\d+ ", b.text.strip()):
            continue
        prev = blocks[i - 1] if i > 0 else None
        if prev is None or prev.kind != "para" or prev.text.strip():
            continue
        px = prev.xml()
        if "<w:drawing" in px or "<w:pict" in px or "<w:object" in px \
                or "w:highlight" in px:
            continue
        report.append({"item": u"空段落图片位", "block": prev.id,
                       "text": u"（题注 %r 前）" % b.text.strip()[:20],
                       "suggest": u"图片槽（定位到题注前的空段落，请人工确认）"})
    # ③ 措辞候选（结论句/小结句）
    for b in blocks:
        t = b.text.strip()
        if t.startswith(u"通过有限元计算分析"):
            report.append({"item": u"措辞候选（结论句）", "block": b.id, "text": t[:40],
                           "suggest": u"条件措辞槽（按段落开头文字定位）"})
        if t.startswith(u"综合上所述"):
            report.append({"item": u"措辞候选（小结句）", "block": b.id, "text": t[:40],
                           "suggest": u"可选的第二条件措辞槽（未声明时原样保留并提示）"})
    # ④ 第 5 章静态枚举（keep_and_warn）
    for b in blocks:
        if b.chapter and re.match(r"^\d+）", b.text.strip()):
            report.append({"item": u"静态工况枚举", "block": b.id, "text": b.text.strip()[:20],
                           "suggest": u"枚举外旧值原样保留并告警（N≠3 时旧文案属已知残留）"})
    # ⑤ 空浮动 VML 文本框登记
    for b in blocks:
        for pm in re.finditer(r"<w:pict\b.*?</w:pict>", b.xml(), re.S):
            seg = pm.group(0)
            txt = tdroox.fragment_text(seg).strip()
            if not txt:
                report.append({"item": u"空浮动文本框", "block": b.id,
                               "text": u"（空文本框，untouched 自然保留）",
                               "suggest": u"该文本框已登记，防止被误清理"})
    # ⑥ 封面残留字面（0-0JW；页眉页脚残留由 hf 扫描 warn 承担）
    for b in blocks:
        if u"0-0JW" in b.text:
            report.append({"item": u"封面残留文字 0-0JW", "block": b.id, "text": b.text.strip()[:30],
                           "suggest": u"已登记并告警（本版不改写，建议修订模板去除该残留）"})
    literal_records.extend(report)   # 报告项并入 index 输出便于检索
    return literal_records


def _feature_scan(doc, blocks):
    # type: (str, List[Block]) -> List[str]
    """S5-1 模板特性清单 warn（嵌套表格/OMML/图表 SmartArt/多分栏/竖排/
    脚注占位/w:sdt/fldSimple/高亮跨度内 w:br,w:tab——本模板实测全 0）"""
    warns = []
    for bi, blk in enumerate(blocks):
        if blk.kind != "table":
            continue
        inner = len(re.findall(r"<w:tbl>", blk.xml())) - 1
        if inner:
            warns.append(u"块 %s 含嵌套表格（表中有表，需人工确认）" % blk.id)
    if re.search(r"<m:oMath[ >]", doc):
        warns.append(u"检测到公式对象（OMML）")
    if re.search(r"<w:sdt[ >]", doc):
        warns.append(u"检测到内容控件包裹（w:sdt）")
    if re.search(r"<w:fldSimple", doc):
        warns.append(u"检测到简单域（w:fldSimple，不在域处理规则内，仅提示）")
    for sm in re.finditer(r"<w:cols[^>]*w:num=\"(\d+)\"", doc):
        if int(sm.group(1)) > 1:
            warns.append(u"检测到多分栏排版")
    if re.search(r'<w:textDirection w:val="(tbRl|btLr)"', doc):
        warns.append(u"检测到竖排文本")
    if re.search(r"<w:footnoteReference", doc):
        warns.append(u"检测到脚注占位引用")
    # 高亮 run 内 w:br/w:tab（CA-04：此类 run 不参与跨度归并与跨界拼接——
    # 跨度永不跨越拼接边界；文本段处置需人工确认）
    for blk in blocks:
        hit_break = False
        for r in tdroox.iter_runs(blk.xml()):
            if r.highlight and r.has_text and r.has_break:
                hit_break = True
                break
        if hit_break:
            warns.append(u"块 %s 高亮文字内含换行/制表符（拼接边界："
                         u"该段文字不参与跨行拼接匹配，需人工确认）" % blk.id)
    return warns


def _dump_rules_json(draft):
    # type: (Dict[str, Any]) -> bytes
    """规则草稿落盘：JSON+整行 # 注释头（编写蓝本；strip_line_comments 兼容）
    RC-01：文件首行自声明注释约定（标准 JSON 解析器需先剥整行 # 注释）"""
    head = (
        "# 本文件含整行 # 注释（JSONC 约定）：由 GUI/命令行工具剥离注释后解析，\n"
        "# 标准 JSON 解析器直接解析会报错；手工编辑请保留该约定（不支持行尾注释）。\n"
        "# 规则层候选草稿（digest 自动生成）——人工确认检查单（D-18）把关后定版：\n"
        "# □键语义×槽语义对应 □occurrence 对号（对照消化报告 hl_001…）□格式化规则\n"
        "# □死子节剔除与字面改写声明 □表格列键与表头策略 □措辞分支与标缺文案 □OLE 处置态\n"
        "# 整行 # 注释在加载时剥除；不支持行尾注释（03 §2.2）。\n")
    body = json.dumps(draft, ensure_ascii=False, indent=1)
    return (head + body).encode("utf-8")


def _now():
    # type: () -> str
    import datetime
    return datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")


def _render_report_text(report):
    # type: (Dict[str, Any]) -> str
    lines = []
    st = report["stats"]
    # DX-15：报告头导读（每节一句话+下一步动作指引）
    lines.append(u"== 消化报告：%s ==" % report["template_id"])
    lines.append(u"导读：候选清单=模板内高亮占位与槽声明的对账（需人工确认）；"
                 u"非高亮字面报告=不需建槽但需处置的模板字面；warn 节=模板特性与残留登记。")
    lines.append(u"下一步：规则层草稿可用命令行工具取出/回填编辑（get 取出→人工修改→put 回填），"
                 u"或使用导入向导步③编辑引导。")
    lines.append(u"容器：%s" % report["container"])
    lines.append(u"部件对账：%d/%d 有去向 | 块数=%d | 章=%d | 表=%d | 节=%d"
                 % (st["parts_dispositioned"], st["source_parts"], st["blocks"],
                    st["chapters"], st["tables"], st["sections"]))
    lines.append(u"域：fldChar begin=%d（instrText %d）| 书签=%d（游标 %d）| OLE=%d | PAGEREF 死条目=%d"
                 % (st["fields_fldchar_begin"], st["fields_instrtext"], st["bookmarks"],
                    st["cursor_bookmarks"], st["ole_objects"],
                    len(report["fields_dead_pageref"])))
    acc = st["highlight_accounting"]
    lines.append(u"高亮会计学：%d 总 = %d 文本run + %d 域字符run + %d 空run + %d 段落标记"
                 u" + %d br/tab排除run"
                 % (st["highlights_total_in_blocks"], acc["text_runs_in_spans"],
                    acc["field_char_runs"], acc["empty_wt_runs"], acc["para_marks"],
                    acc.get("break_excluded_runs", 0)))
    lines.append(u"归并：跨度=%d | 唯一短语=%d | 建议命中=%d（%.0f%%）"
                 % (st["highlight_spans"], st["unique_phrases"], st["suggest_hits"],
                    st["suggest_rate"] * 100))
    sm = report.get("suggest_table") or {}
    lines.append(u"建议表：%s%s（T0a 伴生覆盖内置，归一化匹配；哈希 %s）"
                 % (sm.get("source", "builtin"),
                    ("：" + sm["companion"]) if sm.get("companion") else u"（无伴生文件）",
                    sm.get("sha1") or u"-"))
    lines.append(u"引擎托管子跨度（SEQ 缓存/题注工况名）：%d" % st["engine_managed"])
    lines.append(u"---- 候选清单（人工确认，引擎托管项已排除 S5-4）----")
    for c in report["candidates"]:
        if c["in_field_result"]:
            continue
        lines.append(u"%s blk=%s occ=%s [%s] %r => %s"
                     % (c["id"], c["block"], c["occurrence"], c["managed"],
                        c["text"], c.get("suggest_bind")))
    lines.append(u"---- 非高亮需处置字面报告（D-10/D-24 六项）----")
    for r in report["literal_report"]:
        if "item" in r:
            lines.append(u"[%s] %s：%s => %s" % (r["item"], r["block"], r["text"], r["suggest"]))
    if report.get("loop_detect_evidence"):
        lines.append(u"---- 循环范围探测依据（loop_detect_evidence，仅报告不入 rules）----")
        for e in report["loop_detect_evidence"]:
            lines.append(u"章 %s %r 剥章号=%r 命中工况N模式=%s 体文本长度=%d 入dead=%s"
                         % (e.get("chapter"), e.get("heading"), e.get("stripped"),
                            e.get("matched"), e.get("body_len", 0), e.get("dead")))
    if report.get("figure_report"):
        lines.append(u"---- 图号归类（figure_no 逐槽命中表，S6 实跑门核对数据源）----")
        for f in report["figure_report"]:
            lines.append(u"%s => figure_no=%r sub_index=%r"
                         % (f.get("bind"), f.get("figure_no"), f.get("sub_index")))
    if report["fields_dead_pageref"]:
        lines.append(u"---- PAGEREF 死条目（已知残留，刷新自愈 H-10）----")
        for d in report["fields_dead_pageref"]:
            lines.append(u"%s @%s" % (d["instr"], d["block"]))
    if report["warnings"]:
        lines.append(u"---- warn（%d）----" % len(report["warnings"]))
        for w in report["warnings"]:
            lines.append(u"! %s" % w)
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# verify_roundtrip（FR-31①：提炼产物基准——T-01-⑤ 口径）
# ---------------------------------------------------------------------------

def verify_roundtrip(src_docx_path, container_path):
    # type: (str, str) -> Dict[str, Any]
    """解包容器与源 docx：资产化部件逐字节 diff + manifest 对账 30 部件
    全有去向核对。返回 DiffReport（ok/明细）。"""
    src = tdroox.read_package(src_docx_path)
    con = tdroox.read_package(container_path)
    manifest = json.loads(con["manifest.json"].decode("utf-8"))
    diffs = []
    for p in manifest["parts"]:
        sp, disp, store = p["source_part"], p.get("disposition"), p.get("store")
        if disp == "asset":
            if store not in con:
                diffs.append({"part": sp, "issue": u"容器缺少资产部件 %s" % store})
            elif con[store] != src.get(sp):
                diffs.append({"part": sp, "issue": u"资产部件与源逐字节不一致"})
        # content_blocks / engine_rebuild 不比对字节（T-01-⑤）
    missing_disp = [p["source_part"] for p in manifest["parts"] if not p.get("disposition")]
    return {
        "ok": not diffs and not missing_disp,
        "byte_diffs": diffs,
        "parts_without_disposition": missing_disp,
        "parts_total": len(manifest["parts"]),
    }


# ---------------------------------------------------------------------------
# upgrade_container（R11：重消化+新旧 rules 结构化 diff）
# ---------------------------------------------------------------------------

def upgrade_container(src_docx_path, old_container, out_dir):
    # type: (str, str, str) -> Dict[str, Any]
    """重消化出新容器 + 新旧 rules.json 结构化 diff 报告（对齐键=六层结构
    路径，非短语字面——D-20）；首期不做自动合并，人工合并后强制重走
    02 §2.3 步骤 3~6。
    CA-03：先读旧容器（rules 基线+manifest 基线）再消化新 docx——旧容器
    字节只读；消化前预判输出落点与旧容器同路径即阻断（提示换输出目录），
    人工确认定版的旧容器绝不被覆盖、diff 不再退化为自比。"""
    old_con = tdroox.read_package(old_container)
    old_rules = json.loads(strip_jsonc(old_con["rules/rules.json"].decode("utf-8")))
    old_manifest = json.loads(old_con["manifest.json"].decode("utf-8"))
    # 输出落点预判（与 digest 同名规则一致）：<out_dir>/<template_id>.rtdoc
    template_id = re.sub(r"[^0-9A-Za-z\-_]+", "-", os.path.splitext(
        os.path.basename(src_docx_path))[0]).strip("-").lower() or "template"
    predicted = os.path.abspath(os.path.join(out_dir, template_id + ".rtdoc"))
    if predicted == os.path.abspath(old_container):
        raise DigestBlocked(
            u"升级输出将覆盖旧容器（%s）——CA-03 禁止覆盖人工定版容器，"
            u"请改用其他输出目录后重试" % old_container)
    report = digest(src_docx_path, out_dir)
    new_con = tdroox.read_package(report["container"])
    new_rules = json.loads(strip_jsonc(new_con["rules/rules.json"].decode("utf-8")))
    diff = _rules_diff(old_rules, new_rules)
    diff_path = report["container"].replace(".rtdoc", "_upgrade_diff.json")
    with io.open(diff_path, "w", encoding="utf-8") as f:
        f.write(json.dumps(diff, ensure_ascii=False, indent=1))
    report["upgrade_diff"] = diff
    report["upgrade_diff_path"] = diff_path
    report["upgrade_old_template_id"] = old_manifest.get("template_id")
    return report


def strip_jsonc(text):
    # type: (str) -> str
    return tdrrules.strip_line_comments(text)


def _rules_diff(old, new):
    # type: (Dict[str, Any], Dict[str, Any]) -> Dict[str, Any]
    """六层结构路径对齐 diff（added/removed/changed 逐条）"""
    out = {"added": [], "removed": [], "changed": []}

    def walk(a, b, path):
        # type: (Any, Any, str) -> None
        if isinstance(a, dict) and isinstance(b, dict):
            for k in sorted(set(a.keys()) | set(b.keys())):
                if k not in a:
                    out["added"].append({"path": path + "." + str(k)})
                elif k not in b:
                    out["removed"].append({"path": path + "." + str(k)})
                else:
                    walk(a[k], b[k], path + "." + str(k))
        elif isinstance(a, list) and isinstance(b, list):
            for i in range(max(len(a), len(b))):
                pa = "%s[%d]" % (path, i)
                if i >= len(a):
                    out["added"].append({"path": pa})
                elif i >= len(b):
                    out["removed"].append({"path": pa})
                else:
                    walk(a[i], b[i], pa)
        elif a != b:
            out["changed"].append({"path": path, "old": a, "new": b})

    walk(old, new, "$")
    return out


# ---------------------------------------------------------------------------
# 命令行入口
# ---------------------------------------------------------------------------

def main(argv):
    # type: (List[str]) -> int
    if len(argv) >= 1 and argv[0] == "verify_roundtrip":
        if len(argv) != 3:
            sys.stderr.write(u"usage: tdr_digest.py verify_roundtrip <src.docx> <container>\n")
            return 2
        rep = verify_roundtrip(argv[1], argv[2])
        # DX-09：先给一句人话结论（JSON 保留为机器可读附加输出）
        if rep["ok"]:
            sys.stdout.write(u"[digest] 回读校验：通过（%d 部件对账全部有去向，"
                             u"资产逐字节一致）\n" % rep["parts_total"])
        else:
            sys.stdout.write(u"[digest] 回读校验：未通过（差异 %d 处，明细见下方 JSON）\n"
                             % len(rep["byte_diffs"]))
        sys.stdout.write(json.dumps(rep, ensure_ascii=False, indent=1) + "\n")
        return 0 if rep["ok"] else 1
    if len(argv) >= 1 and argv[0] == "upgrade_container":
        if len(argv) != 4:
            sys.stderr.write(u"usage: tdr_digest.py upgrade_container <src.docx> <old.rtdoc> <out_dir>\n")
            return 2
        try:
            rep = upgrade_container(argv[1], argv[2], argv[3])
        except DigestBlocked as e:
            sys.stderr.write(u"[digest] 升级阻断：%s\n" % e.reason)
            return 1
        sys.stdout.write(json.dumps({"container": rep["container"],
                                     "upgrade_diff": rep.get("upgrade_diff")},
                                    ensure_ascii=False, indent=1) + "\n")
        return 0
    # T0a：--suggest 可选参数（与既有位置参数风格并存，缺省=同名自动发现）
    suggest_path = None   # type: Optional[str]
    args = list(argv)
    if "--suggest" in args:
        i = args.index("--suggest")
        if i + 1 >= len(args):
            sys.stderr.write(u"usage error: --suggest 需要文件路径参数\n")
            return 2
        suggest_path = args[i + 1]
        del args[i:i + 2]
    if len(args) != 2:
        sys.stderr.write(u"usage: tdr_digest.py <src.docx> <out_dir> [--suggest <path>]\n"
                         u"       tdr_digest.py verify_roundtrip <src.docx> <container>\n"
                         u"       tdr_digest.py upgrade_container <src.docx> <old.rtdoc> <out_dir>\n"
                         u"退出码：0=成功，1=失败（详见输出），2=用法错误\n")
        return 2
    src, out_dir = args[0], args[1]
    try:
        report = digest(src, out_dir, suggest_path)
    except DigestBlocked as e:
        # DX-05：单流输出（GUI 按本行协议解析；stderr 重复份/BLOCKED 英文标记撤除）
        sys.stdout.write(u"[digest] 前置校验阻断：%s\n" % e.reason)
        return 1
    st = report["stats"]
    sys.stdout.write(u"[digest] 完成：容器=%s\n" % report["container"])
    sys.stdout.write(u"[digest] 部件对账 %d/%d | 块=%d | 高亮跨度=%d 唯一短语=%d | warn=%d\n"
                    % (st["parts_dispositioned"], st["source_parts"], st["blocks"],
                       st["highlight_spans"], st["unique_phrases"], len(report["warnings"])))
    # DX-08：完成行给出报告文件路径（warn 明细与编辑中提示只在报告内）
    report_txt = os.path.splitext(report["container"])[0] + "_digest_report.txt"
    sys.stdout.write(u"[digest] 报告=%s（含 %d 条 warn 明细，见报告尾节）\n"
                     % (report_txt, len(report["warnings"])))
    return 0


if __name__ == "__main__":
    sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8")
    sys.stderr = io.TextIOWrapper(sys.stderr.buffer, encoding="utf-8")
    sys.exit(main(sys.argv[1:]))
