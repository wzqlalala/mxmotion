#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""tdr_engine.py——模板化 DOCX 报告渲染引擎（运行期子进程主入口，M1~M6 全链）。

用法：<python> tdr_engine.py <container.rtdoc> <dataset.json> <output.docx>
                [--compare <src_docx> <report_dir>]
  --compare：试导出比对模式（T-10）——导出成功后自动产基准①② diff 报告+
  残留计数（基准③④⑤人工核对清单），报告落 report_dir；不影响退出码。

链路（03-技术路线 §4.4，全部行为以 03/04-第3轮 字面为准）：
  M1 容器校验：manifest SHA1 对账+双版本检查+输入上限（S5-3）+rules 三层校验
    （复用 tdrrules，含 expect×tables[] 交叉核对）+rels 闭包不变量校验
    （T-01-②）——失败 exit!=0+结构化错误行，不留半成品；
  M3 资产装载与定位：容器内存解包（全程只读，E9 幂等基础）+槽→宿主块定位
    （B4：容器模板块唯一命中语义）；
  M4 装配与结构变换（白名单=02 §2.2 L4）：文本槽[域硬边界+域外子跨度单 run
    合并+域指令区只清高亮零结构改动（C3-01 R-b）]/表格槽[行组模板+vMerge
    restart/continue 成组复制/成组删除（C3-03/H-02）]/循环章[instantiate_loop：
    6.3 死子节剔除、每工况完整章（U-05）、字面"工况一" literal_rewrite（跨 run
    匹配、域回避 R-d）、renumber K_i=5+i（H-06 显式公式；子节连续重排 K_i.1/
    .2/.3；结论章=N+6 following_shift）、书签唯一化+REF 指令同步改写、
    _GoBack 剥离（H-11）、题注域后子跨度隐式承接（R3-01）]/图片槽[三形态锚点
    +版心/格宽等比]/条件措辞[句内槽先于整句槽（C3-07）+default 分支整句替换]/
    OLE preserve；末段全篇清高亮收口（run rPr+段落标记 rPr 双处，T-22）；
  M5 打包与域处理：资产化部件逐字节落包+块序重组 document.xml+关系续号重建
    +[Content_Types].xml 与 _rels/.rels 重建（MSFT 扩展类型映射 T-01-④）
    +docPr id 全篇重算+媒体接力（A-06 参数化）+TOC 置 dirty（settings 注入
    updateFields；空数据导出豁免——R4 双态口径）+SEQ 域缓存按文档序重算/
    REF 缓存尾数联动（TOC 缓存 PAGEREF 豁免——C3-08）+收尾全 rels Target
    在包内复核（T-01-③）；
  M6 消息回传：stdout 单行 JSON 阶段消息 print 强制 flush（T-14/A-02），
    stderr=异常栈；退出码=成败唯一判据（T-16/A-05）；
  finish_atomic：<out>.tdr_tmp<pid> 临时件→os.replace 原子改名（无 pre-delete
    ——T-13/A-01）；失败文案映射 PermissionError→"文件可能正被打开"/
    ENOSPC→"磁盘空间不足"（C3-09/H-17 单列）/其余 OSError→"输出目录不可写
    或路径无效（含 >260 字符长路径）"。

工程约束：python 3.7 兼容（typing.Dict/List/Tuple；open 显式 encoding；
stdout 写 JSON-lines 强制 flush）。

二期（08/09 蓝图批次 A，2026-11-12）：①缺项策略覆盖键 FR-211/212——数据集
顶层 missing_policy_override（缺省/null/空串=一期语义；三枚举=tdrrules.
MISSING_POLICY_ENUM），Ctx 构造期读入、_slot_policy 统一解析序，M1 契约校验
（非法值=条目级错误，引擎与 tdr_validate 双消费端一次覆盖），生效告警恰 1 条
（E2.6）；②R2-03 修复 FR-261——iter_paragraph_spans 混合块（表+表外段）
顶层直系 w:p 并入枚举（文档序并集，纯块逐字节一致）。

【BUG-303/304 修复 2026-11-20】①_slot_policy 解析序改订=槽级 missing_policy
显式声明＞数据集 override＞L5 全局（产品口径：槽级显式声明优先，全局 override
仅对无槽级声明槽生效；htsy 等无槽级声明容器行为零变化——旧序 override＞槽级
曾把改版容器求解器软件名 keep_blank 覆盖写成"-"）；②章标题字面改写单趟化：
_literal_rewrite 全部命中按原始段落一次收集（重叠防御取左缘）、自右向左改写、
替换结果不再参与匹配（无重扫循环=结构上不可级联）——手动工况名含匹配字面
（如"强度工况一"含"工况一"）不再 61 重前缀增殖；不含字面的常规工况名输出
与旧实现逐字节一致（每命中恰改写一次）。
"""

import bisect
import hashlib
import io
import math
import posixpath
import json
import os
import re
import sys
import traceback
from typing import Any, Dict, List, Optional, Tuple
from xml.parsers import expat

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import tdroox   # noqa: E402
import tdrrules  # noqa: E402


def sha1_bytes(data):
    # type: (bytes) -> str
    return hashlib.sha1(data).hexdigest()


# 引擎内建输入上限硬下限（CA-08/S5-3：manifest 声明值与内建值取更严者——
# 篡改 manifest 解除防线不可行；CC-10：cases 数上限在此口径内执行）
ENGINE_INPUT_LIMITS = {
    "max_parts": 500,               # 部件数上限
    "max_part_bytes": 209715200,    # 单部件 200MB
    "max_total_bytes": 1073741824,  # 容器解压总体积 1GB
    "max_ratio": 500,               # 解压比率上限
}
# 数据集 cases 上限（CC-10：主链耗时随工况数超线性增长，GUI 120s 看门狗
# 在大 N 必杀；超限=可读拒载文案而非无界运行）
MAX_CASES = 200
# manifest.json 读取上限（限量读 manifest 自身的保护帽）
_MANIFEST_CAP = 8388608   # 8MB


def _effective_limits(manifest):
    # type: (Dict[str, Any]) -> Dict[str, int]
    """声明值 ∩ 内建硬下限（逐键取更严者；缺省/非法值回落内建——CA-08）"""
    declared = manifest.get("input_limits") or {}
    eff = {}
    for k, builtin in ENGINE_INPUT_LIMITS.items():
        try:
            dv = int(declared.get(k, builtin))
        except (TypeError, ValueError):
            dv = builtin
        if dv <= 0:
            dv = builtin
        eff[k] = min(dv, builtin)
    return eff


def _manifest_integrity_ok(manifest):
    # type: (Dict[str, Any]) -> Optional[bool]
    """manifest 自身完整性锚复核（CC-09）：digest 落盘时对"除锚外字段的
    规范化 JSON（sort_keys 紧凑形态）"计算 SHA1 存入 manifest_sha1；M1 重算
    比对。旧格式容器（无锚）返回 None（向后兼容跳过）；相符 True；不符 False。"""
    want = manifest.get("manifest_sha1")
    if not want:
        return None
    core = dict((k, v) for k, v in manifest.items() if k != "manifest_sha1")
    got = sha1_bytes(json.dumps(core, ensure_ascii=False,
                                sort_keys=True).encode("utf-8"))
    return got == want


# ---------------------------------------------------------------------------
# M6 消息回传（JSON-lines + 强制刷新，T-14/A-02）
# ---------------------------------------------------------------------------

def emit_stage(stage, pct, msg=""):
    # type: (str, int, str) -> None
    sys.stdout.write(json.dumps({"stage": stage, "pct": int(pct), "msg": msg},
                                ensure_ascii=False) + "\n")
    sys.stdout.flush()


def emit_failed(msg, errors=None, details=None):
    # type: (str, Optional[List[str]], Optional[List[str]]) -> None
    # details=排障技术串（可选附加键；GUI 只读 msg+errors，附加键透传无害）
    payload = {"stage": "failed", "pct": 0, "msg": msg}
    if errors:
        payload["errors"] = errors
    if details:
        payload["details"] = details
    sys.stdout.write(json.dumps(payload, ensure_ascii=False) + "\n")
    sys.stdout.flush()


class EngineError(Exception):
    def __init__(self, msg, errors=None, details=None):
        # type: (str, Optional[List[str]], Optional[List[str]]) -> None
        # 【向导校验文案人话化 2026-11-19】details=排障用技术串（实现细节：
        # slots[N].bind/键名原文），与用户可见 errors（人话句）分通道——
        # tdr_validate 打印"[validate] 详情（排障用）"行进日志/CLI，GUI 按
        # "  - "bullet 协议不透传（缺省 None=旧调用点零回归）
        super(EngineError, self).__init__(msg)
        self.msg = msg
        self.errors = errors or []
        self.details = details or []


# ---------------------------------------------------------------------------
# M1 容器校验
# ---------------------------------------------------------------------------

class Container(object):
    """容器内存形态（全程只读）：manifest/rules/index/资产字节/块 XML 列表"""

    def __init__(self):
        self.manifest = {}       # type: Dict[str, Any]
        self.rules = {}          # type: Dict[str, Any]
        self.index = {}          # type: Dict[str, Any]
        self.store_bytes = {}    # type: Dict[str, bytes]
        self.blocks = []         # type: List[Dict[str, Any]]  # [{"id","xml","meta"}]
        self.store_to_source = {}   # type: Dict[str, str]


def _check_policy_override(dataset):
    # type: (Optional[Dict[str, Any]]) -> List[str]
    """数据集顶层覆盖键契约校验（二期 FR-211/212，08 §2.2/09 §4.2）：缺省/
    null=不覆盖；空串=按缺省处理（GUI 恒不发空串——CB-08 口径）；非字符串
    或不在三枚举=条目级错误（定位 missing_policy_override+原因，FR-13
    bullets 形态）。枚举复用 tdrrules.MISSING_POLICY_ENUM 不复制（与规则层
    槽级 missing_policy 同域三值）。"""
    if not isinstance(dataset, dict):
        return []
    ov = dataset.get("missing_policy_override")
    if ov is None:
        return []
    if not isinstance(ov, str):
        return [u"数据集缺项策略改设（missing_policy_override）必须为文字（实测 %s）：只能填 %s 之一，"
                u"或不填=不改设"
                % (type(ov).__name__, " / ".join(tdrrules.MISSING_POLICY_ENUM))]
    if ov == "":
        return []
    if ov not in tdrrules.MISSING_POLICY_ENUM:
        return [u"数据集缺项策略改设（missing_policy_override）取值有误 %r：只能填 %s 之一，"
                u"或不填=不改设"
                % (ov, " / ".join(tdrrules.MISSING_POLICY_ENUM))]
    return []


def load_and_verify_container(path, dataset):
    # type: (str, Dict[str, Any]) -> Container
    """M1（失败抛 EngineError，不留半成品）。读包走两阶段限量路径（CA-05/
    CA-08）：先零解压中央目录预检（内建硬下限）→限量读 manifest→声明值∩
    内建值取更严者→（必要时二次预检）→逐条目限量流式读取——内存峰值不再
    先于检查发生，篡改 manifest 不能解除防线。"""
    if not os.path.isfile(path):
        raise EngineError(u"规则模板容器不存在：%s" % path)
    try:
        tdroox.zip_preflight(path, ENGINE_INPUT_LIMITS)   # ⓪ 内建硬下限零解压预检
        manifest_bytes = tdroox.read_entry_limited(path, "manifest.json", _MANIFEST_CAP)
    except tdroox.PackageLimitError as e:
        raise EngineError(u"%s（超出输入规模上限，已拒绝处理）" % e)
    except Exception as e:
        raise EngineError(u"容器损坏或非 rtdoc 格式（无法按 zip 解包），请重新提炼：%s" % e)
    con = Container()
    con.manifest = {}
    if manifest_bytes is not None:
        try:
            con.manifest = json.loads(manifest_bytes.decode("utf-8"))
        except Exception as e:
            raise EngineError(u"manifest.json 解析失败：%s" % e)
    # manifest 自身完整性锚（CC-09：旧格式容器无锚=跳过，向后兼容）
    anchor_ok = _manifest_integrity_ok(con.manifest)
    if anchor_ok is False:
        raise EngineError(u"manifest 完整性检查失败（manifest 被改动，请重新提炼）")
    limits = _effective_limits(con.manifest)
    try:
        if limits != ENGINE_INPUT_LIMITS:
            tdroox.zip_preflight(path, limits)   # 声明值更严时按声明口径再预检
        store_bytes = tdroox.read_package_limited(path, limits)
    except tdroox.PackageLimitError as e:
        raise EngineError(u"%s（超出输入规模上限，已拒绝处理）" % e)
    except Exception as e:
        raise EngineError(u"容器损坏或非 rtdoc 格式（无法按 zip 解包），请重新提炼：%s" % e)
    con.store_bytes = store_bytes
    for required in ("manifest.json", "rules/rules.json", "assets/content/index.json"):
        if required not in store_bytes:
            raise EngineError(u"容器缺少关键文件 %s（请重新提炼）" % required)
    # 双版本检查（NFR-6：大版本不符拒载）
    fmaj = str(con.manifest.get("format_version", "")).split(".")[0]
    if fmaj != tdrrules.FORMAT_VERSION.split(".")[0]:
        raise EngineError(u"格式版本不符（容器 %s，引擎支持 %s.x）：请升级程序或按新格式重新提炼"
                          % (con.manifest.get("format_version"), tdrrules.FORMAT_VERSION))
    rmaj = str(con.manifest.get("rules_format_version", "")).split(".")[0]
    if rmaj != tdrrules.RULES_FORMAT_VERSION.split(".")[0]:
        raise EngineError(u"规则格式版本不符（%s）：请重新提炼" % con.manifest.get("rules_format_version"))
    # 输入上限（S5-3）已在限量读包阶段按 min(声明, 内建) 双重预检执行——
    # 此处对读入结果做一次复核（防中央目录谎报 file_size 的兜底面）
    limits = _effective_limits(con.manifest)
    total = 0
    if len(store_bytes) > limits["max_parts"]:
        raise EngineError(u"容器部件数超输入上限")
    for _n, v in store_bytes.items():
        total += len(v)
        if len(v) > limits["max_part_bytes"]:
            raise EngineError(u"容器存在超单件体积上限的部件")
    if total > limits["max_total_bytes"]:
        raise EngineError(u"容器解压总体积超上限")
    # SHA1 逐部件对账（E5 运行期：不符即拒载；仅资产化部件——T-01-⑤）
    bad = []
    for p in con.manifest.get("parts", []):
        if p.get("disposition") != "asset":
            continue   # content_blocks/engine_rebuild 部件不按字节对账
        st, want = p.get("store"), p.get("sha1")
        data = store_bytes.get(st)
        if data is None:
            bad.append(p.get("source_part", st))
        elif sha1_bytes(data) != want:
            bad.append(p.get("source_part", st))
    if bad:
        raise EngineError(u"完整性检查失败（部件被改动，请重新提炼）：%s" % ", ".join(bad))
    # 规则层加载（JSON+注释剥离）与三层校验
    try:
        con.rules = tdrrules.load_rules(store_bytes["rules/rules.json"].decode("utf-8"))
    except ValueError as e:
        raise EngineError(u"规则层非法：%s" % e)
    try:
        con.index = json.loads(store_bytes["assets/content/index.json"].decode("utf-8"))
    except Exception as e:
        raise EngineError(u"块索引解析失败（请重新提炼）：%s" % e)
    # 二期 FR-212：数据集顶层覆盖键契约校验（引擎 main 与 tdr_validate 经 M1
    # 双消费端一次覆盖——09 §3）；引擎 main 侧形状预检已先行（_check_dataset_shape）
    ov_errors = _check_policy_override(dataset)
    if ov_errors:
        raise EngineError(u"数据集缺项策略改设项有误 %d 条" % len(ov_errors), ov_errors)
    rule_errors = tdrrules.validate_rules(con.rules, con.index, dataset)
    hard = [e for e in rule_errors if not e.is_warn]
    if hard:
        # 【向导校验文案人话化 2026-11-19】用户可见 msg/errors=人话头+序数+
        # 锚点原文+原因与指引；实现细节（旧"[slots[0].bind] 锚点=…"技术串）
        # 移入 details 分通道（tdr_validate 详情行/GUI 不透传）。"规则校验
        # 失败 N 条"旧头无 contains() 判据引用（GUI 仅判"版本不符"）=换文案安全
        raise EngineError(tdrrules.hard_fail_header(len(hard)),
                          tdrrules.hard_fail_lines(hard),
                          details=[str(e) for e in hard])
    # 块装载（与 index.blocks 一一对应）
    n_blocks = int(con.manifest.get("blocks", {}).get("count", 0))
    index_blocks = con.index.get("blocks", [])
    if len(index_blocks) != n_blocks:
        raise EngineError(u"块索引与 manifest 计数不一致（请重新提炼）")
    con.blocks = []
    for i in range(n_blocks):
        key = "assets/content/blk_%03d.xml" % i
        if key not in store_bytes:
            raise EngineError(u"内容块 %s 缺失（请重新提炼）" % key)
        con.blocks.append({"id": index_blocks[i].get("id", "blk_%03d" % i),
                           "xml": store_bytes[key].decode("utf-8"),
                           "meta": index_blocks[i]})
    for p in con.manifest.get("parts", []):
        con.store_to_source[p.get("store", "")] = p.get("source_part", "")
    _verify_rels_closure(con)
    return con


def _verify_rels_closure(con):
    # type: (Container) -> None
    """rels 闭包不变量（T-01-②）：凡被 rels 引用的部件必须在容器资产内存在
    （单侧弃用=错误）。检查对象=容器内**实际存在**的 rels 部件 + manifest.
    package_rels（包级）。CC-02：可选部件（如 htsy 特有的 customizations.
    xml.rels、精简包无 document.xml.rels）缺席≠错误——按实际存在驱动闭包
    检查，缺席即视为无该侧引用；一旦存在则其引用必须闭合。"""
    # 凡被 rels 引用的部件必须在容器内存在（按源部件名集合核对——容器 store
    # 名经 manifest 对账表映射回源名；document.xml 以内容块形态存在）
    store_bytes = con.store_bytes
    checks = [(s, "word/") for s in ("assets/rels/document.xml.rels",
                                     "assets/rels/customizations.xml.rels")
              if s in store_bytes]
    checks.append(("__package_rels__", ""))
    source_names = set(p.get("source_part") for p in con.manifest.get("parts", []))
    source_names.add("word/document.xml")
    problems = []
    for store, base in checks:
        if store == "__package_rels__":
            xml = con.manifest.get("package_rels", "")
        else:
            xml = store_bytes[store].decode("utf-8")
        for m in re.finditer(r'<Relationship\b([^>]*)/>', xml):
            attrs = m.group(1)
            if 'TargetMode="External"' in attrs:
                continue
            tm = re.search(r'\bTarget="([^"]+)"', attrs)
            if not tm:
                continue
            target = tm.group(1).replace("\\", "/").lstrip("/")
            full = target if (not base or target.startswith(base)) else base + target
            full = posixpath.normpath(full)   # ../customXml/x → customXml/x
            if full not in source_names:
                problems.append(u"%s -> %s" % (store, target))
    if problems:
        raise EngineError(u"容器内部链接不完整（引用了不存在的部件，请重新提炼）：%s"
                          % "；".join(problems[:5]))


# ---------------------------------------------------------------------------
# 数据集取值（键路径五作用域解析 + 缺项策略告警聚合 T-22）
# ---------------------------------------------------------------------------

class Ctx(object):
    def __init__(self, dataset, rules):
        # type: (Dict[str, Any], Dict[str, Any]) -> None
        self.dataset = dataset
        self.rules = rules
        # FR-211：数据集顶层覆盖键（非空字符串；枚举合法性 M1 已校验）——
        # 三处策略解析点经 _slot_policy 统一消费；生效=告警恰 1 条（E2.6）
        self.policy_override = str(dataset.get("missing_policy_override") or "")
        self.case_warnings = {}   # type: Dict[str, List[str]]
        self.warnings = []        # type: List[str]
        if self.policy_override:
            self.warn(u"缺项策略已由数据集覆盖（missing_policy_override=%s）"
                      % self.policy_override)

    def warn_case(self, case_name, key):
        # type: (str, str) -> None
        self.case_warnings.setdefault(case_name, []).append(key)

    def warn(self, msg):
        # type: (str) -> None
        self.warnings.append(msg)

    def missing_text(self):
        # type: () -> str
        return str((self.rules.get("exception_policy") or {}).get("missing_text", "-"))

    def image_subs(self, key, case_i):
        # type: (str, Optional[int]) -> List[Dict[str, Any]]
        """【Q1 语义修订：动态子图 2026-11-19】【图片槽工况化 2026-11-20】
        images 条目可选 subs 数组（[{"path":..., "caption":...}, ...]）——动态
        子图槽（规则槽 subs="dynamic"）按序连续插入。匹配序与 image.<key>.path
        同一：具体工况条目（case==当前实例工况名）优先，回退通配条目（字段级：
        具体条目无 subs 回退通配 subs）。
        【图片槽工况化消费契约】GUI 子图集合已按（图号槽×工况）独立组织（抓取/
        导入落 "<key>#<序>|case|<工况>" 键→Collector 发射 case 维条目）：逐工况
        实例化（循环章 case_i）消费**该工况自己的 subs 序列与题注**；某工况某图
        号无子图=落该槽缺项策略（不串用其它工况的 subs——具体条目仅按工况名匹
        配）。通配条目回退=兼容锚，仅两类合法来源：①前处理来源槽（pre 无工况维
        =全局集合，全部工况章共享同一前处理画面）；②legacy 数据集（工况化前通配
        存储/旧版 GUI 发射）。case_i=None（非循环章图片槽全局 pass）恒取通配
        =非循环章全局语义。旧数据集全无 subs 字段=[]（单图旧路径零漂移）。"""
        case_name = ""
        if case_i is not None:
            cases = self.dataset.get("cases") or []
            if case_i - 1 < len(cases) and isinstance(cases[case_i - 1], dict):
                case_name = str(cases[case_i - 1].get("name") or "")
        specific = None   # type: Optional[Dict[str, Any]]
        wildcard = None   # type: Optional[Dict[str, Any]]
        for img in self.dataset.get("images") or []:
            if img.get("key") != key:
                continue
            img_case = img.get("case")
            if img_case is not None and case_name \
                    and str(img_case) == case_name:
                if specific is None:
                    specific = img
            elif img_case is None:
                if wildcard is None:
                    wildcard = img
        node = specific if specific is not None else wildcard
        subs = (node or {}).get("subs")
        return subs if isinstance(subs, list) else []

    def resolve(self, bind, case_i=None):
        # type: (str, Optional[int]) -> Tuple[Optional[Any], str]
        """bind 键路径取值，返回 (value, owner_case)。实例键 case.* 经
        instance_binding 语义解析为 cases[case_i-1]；全局共享键白名单
        （materials.*/model_stats.*/manual_fields.*/meta.*）不参与改写（C3-05）。
        【工况级 manual 槽补丁 2026-11-18】case.texts.<叶> 为 digest 工况级
        manual 槽（循环章内 per_case 锚点）的每工况通道：本分支 case.* 前缀
        逐段下钻 cases[case_i-1]["texts"][叶] 即消费，无新增分支——手动工况
        （结果文件无此工况）的值同样从 cases[] 子树取（Collector 手动段
        applyCaseExtras 同一发射面）；缺值=owner=工况名按槽级缺项策略告警，
        不回退全局 manual_fields（绝不静默填同值，否则复现"每工况章同值"
        误分类缺陷）。【表8 工况化 2026-11-19】case.results.stress_peak /
        case.results.reserve_factor=表8 值列逐工况标量通道（引擎 _bind_group_cells
        标量分支写组首行格；Collector 逐工况发射，录入>自动>null）。"""
        b = str(bind)
        ds = self.dataset
        parts = b.split(".")
        if b.startswith("case.") and case_i is not None:
            cases = ds.get("cases") or []
            if case_i - 1 >= len(cases):
                return None, ""
            node = cases[case_i - 1]
            owner = str(node.get("name") or (u"工况%d" % case_i))
            for seg in parts[1:]:
                if not isinstance(node, dict) or seg not in node:
                    return None, owner
                node = node[seg]
            return node, owner
        if b.startswith("materials."):
            leaf = parts[-1]
            arr = ds.get("materials") or []
            return [m.get(leaf) for m in arr], ""
        if b.startswith("image."):
            key = parts[1] if len(parts) > 1 else ""
            field = parts[2] if len(parts) > 2 else "path"
            # 【工况感知】images 条目可选 case 字段：具体工况条目按
            # (key,当前实例工况名) 匹配优先，命中时 owner=工况名（缺图告警
            # 归属相应工况）；【S2 已落实】字段级回退——具体条目存在但该字段
            # （如 caption）缺失/为 null 时回退无 case 条目同字段取值（题注
            # 保持，防静默丢失）。零漂移锚：旧数据集全无 case 字段=specific
            # 恒 None，查找路径与现状逐字节一致。
            case_name = ""
            if case_i is not None:
                cases = ds.get("cases") or []
                if case_i - 1 < len(cases) and isinstance(cases[case_i - 1], dict):
                    case_name = str(cases[case_i - 1].get("name") or "")
            specific = None   # type: Optional[Dict[str, Any]]
            wildcard = None   # type: Optional[Dict[str, Any]]
            for img in ds.get("images") or []:
                if img.get("key") != key:
                    continue
                img_case = img.get("case")
                if img_case is not None and case_name \
                        and str(img_case) == case_name:
                    if specific is None:
                        specific = img
                elif img_case is None:
                    if wildcard is None:
                        wildcard = img
            if specific is not None:
                value = specific.get(field)
                if value is None and wildcard is not None:
                    value = wildcard.get(field)   # S2 字段级回退（题注保持）
                return value, case_name
            if wildcard is not None:
                return wildcard.get(field), ""
            return None, ""
        if b.startswith(("model_stats.", "manual_fields.", "meta.",
                         "conclusion.", "custom.")):
            node = ds.get(parts[0])
            for seg in parts[1:]:
                if not isinstance(node, dict) or seg not in node:
                    return None, ""
                node = node[seg]
            return node, ""
        return None, ""


# ---------------------------------------------------------------------------
# 缺项策略统一解析序（FR-211/212：override > 槽级 > L5 全局，3 解析点共用）
# ---------------------------------------------------------------------------

def _slot_policy(slot, ctx):
    # type: (Dict[str, Any], Ctx) -> str
    """缺项策略统一解析序（08 §2.2/09 §4.2；【BUG-304 解析序改订 2026-11-20】）：
    槽级 missing_policy 显式声明（容器伴生表/向导编辑）→ 数据集 override（非空
    字符串，M1 已校验枚举）→ L5 exception_policy.missing_data → "dash_and_warn"。
    【产品口径】槽级显式声明优先于全局 override——override 仅对未声明槽级策略的
    槽生效（旧序 override＞槽级 曾把改版容器求解器软件名槽级 keep_blank 覆盖写成
    "-"）；对无槽级声明槽（htsy 全槽）两序同值=旧行为零变化回归硬门槛。三处解析
    点（_resolve_slot_value 文本/条件缺项、process_image_slot 缺图与图片校验失败
    两分支）共用本入口，消除三处重复判定的漂移；顺带消除旧图片槽两处无 L5 回退
    漂移（D3-5 已裁定：行为语义变化点=图片槽缺图策略跟随 L5 全局默认；htsy 图片
    槽草稿显式声明 dash，基线产物零变化——S6 行为语义变化点登记）。"""
    slot_policy = slot.get("missing_policy")
    if slot_policy:
        return str(slot_policy)
    if ctx.policy_override:
        return ctx.policy_override
    return str((ctx.rules.get("exception_policy") or {}).get("missing_data",
                                                             "dash_and_warn"))


# ---------------------------------------------------------------------------
# 块内段落遍历（para/表格逐格，与 digest 同构）
# ---------------------------------------------------------------------------

def iter_paragraph_spans(xml):
    # type: (str) -> List[Tuple[int, int]]
    """块内全部段落字节区间（相对块起点坐标，按文档序）。表格分支：表基址
    ra、行基址 ta、格基址 ca 必须全部累加（CA-01/CC-08：旧实现漏加 ra/ta——
    表格内任何文本槽/字面锚点系统性错位、静默不替换甚至按错位字节区间改写）。
    R2-03（FR-261）：混合块（表+表外段）——顶层直系 w:p 与格内段落**并集按
    文档序**产出（旧实现含 w:tbl 即只枚举格内段落并 return，同块表外段不可达：
    occ="all" 漏替换、整数 occurrence 跨块计数少计——B1 并块 warn 拓扑）；
    纯块（htsy 77 块全纯）枚举序与旧实现逐字节一致=回归硬门槛。"""
    out = []   # type: List[Tuple[int, int]]
    if not (xml.lstrip().startswith("<w:tbl") or "<w:tbl>" in xml):
        for pa, pb in tdroox.child_spans(xml, "w:p"):
            out.append((pa, pb))
        return out
    tbl_spans = tdroox.child_spans(xml, "w:tbl")
    for ra, rb in tbl_spans:
        tbl = xml[ra:rb]
        for ta, tb in tdroox.child_spans(tbl, "w:tr"):
            row = tbl[ta:tb]
            for ca, cb in tdroox.child_spans(row, "w:tc"):
                cell = row[ca:cb]
                for pa, pb in tdroox.child_spans(cell, "w:p"):
                    out.append((ra + ta + ca + pa, ra + ta + ca + pb))
    # R2-03：补枚举顶层直系 w:p（落在任何 w:tbl 跨度内的=格内段，已随上方产出）
    for pa, pb in tdroox.child_spans(xml, "w:p"):
        if any(ra <= pa and pb <= rb for ra, rb in tbl_spans):
            continue
        out.append((pa, pb))
    out.sort(key=lambda s: s[0])   # 并集按文档序（CC-03 occurrence 全文档序语义）
    return out


def replace_sub(xml, start, end, new):
    # type: (str, int, int, str) -> str
    return xml[:start] + new + xml[end:]


# ---------------------------------------------------------------------------
# M4 文本槽（C3-01 R-b 域感知替换）
# ---------------------------------------------------------------------------

def _resolve_slot_value(slot, ctx, case_i, match):
    # type: (Dict[str, Any], Ctx, Optional[int], str) -> Tuple[Optional[str], str]
    """槽值解析+缺项策略（E1）：返回 (生效值或 None=保留原文不写, owner_case)。
    block_export=抛 EngineError；keep_highlight=告警后返回 None（不认领命中）；
    无值/dash=标缺值；有值=字符串值。"""
    bind = str(slot.get("bind", ""))
    value, owner = ctx.resolve(bind, case_i)
    if value is None:
        policy = _slot_policy(slot, ctx)   # FR-211 统一解析序（override>槽级>L5）
        if policy == "block_export":
            raise EngineError(u"槽 %r 对应键 %r 无数据，缺项策略为“阻断导出”，已停止导出" % (match, bind))
        if policy == "keep_highlight":
            if owner:
                ctx.warn_case(owner, bind)
            else:
                ctx.warn(u"键 %r 无数据（保留原文）" % bind)
            return None, owner
        if policy == "keep_blank":
            # 【改版模板适配批 2026-11-19】新缺项策略 keep_blank=导出留空：
            # 锚点替换为空串、不打警告（无 ⚠/缺项告警）、不写"-"——求解器
            # 软件名称等"客户自行输入"槽的契约口径（tdrrules 枚举已放行，
            # GUI 缺项显示同步为空）
            return "", owner
        value = ctx.missing_text()
        if owner:
            ctx.warn_case(owner, bind)
        else:
            ctx.warn(u"键 %r 无数据（标缺 %r）" % (bind, value))
        return value, owner
    return str(value), owner


def _plan_apply_text_group(xmls, slot_entries, phrase, ctx, case_i=None, bases=None):
    # type: (List[str], List[Tuple[int, Dict[str, Any]]], str, Ctx, Optional[int], Optional[Dict[int, int]]) -> Tuple[List[str], Dict[int, int], int]
    """BUG-07 计划-应用两阶段：共享锚点短语的一组 text 槽在**原文命中序列快照**
    上一次性分区，再统一套用——任何槽的序号解析不再受前序槽替换影响：
      计划：①整数槽（声明序）认领快照第 k 个命中（bases[si]=此前宿主块已消耗
            命中数，CC-03 跨块口径；整组一次规划时无需）；②"all"槽认领全部
            剩余命中；越界/序号被其他槽认领=显式告警+该槽不替换（绝不静默，
            C3-07/CC-11/E1）；
      应用：（块降序×段降序×段内降序）一次套用（BUG-06 共用核）——同块/同段
            多命中全部落字；包装边界守卫（CC-05）仅跳过该命中并告警。
    返回 (新 xmls, {slot_si: 实际替换数}, 命中总数)。"""
    hits = []   # type: List[Tuple[int, int, int, str, Any]]  # (xi, pa, pb, kind, payload)
    for xi, xml in enumerate(xmls):
        for pa, pb, kind, payload in _find_all_spans(xml, phrase):
            hits.append((xi, pa, pb, kind, payload))
    total = len(hits)
    bases = bases or {}
    claimed = set()      # type: set
    claims = {}          # type: Dict[int, List[int]]
    values = {}          # type: Dict[int, str]
    # ① 整数槽优先认领其序号位（声明序）
    for si, slot in slot_entries:
        occ = slot.get("anchor", {}).get("occurrence", 1)
        if occ == "all":
            continue
        try:
            k = int(occ)
        except (TypeError, ValueError):
            k = 1
        value, _owner = _resolve_slot_value(slot, ctx, case_i, phrase)
        claims[si] = []
        if value is None:
            continue   # keep_highlight/无值=保留原文（缺项告警已发，不认领不告失配）
        values[si] = value
        local = k - 1 - bases.get(si, 0)
        if local < 0:
            continue   # 该 occurrence 已在此前宿主块满足（CC-03 跨块计数）
        if local >= total:
            ctx.warn(u"槽 %r occurrence=%s 命中 %d 处（越界失配，原样保留）"
                     % (phrase, occ, total + bases.get(si, 0)))
            continue
        if local in claimed:
            ctx.warn(u"槽 %r occurrence=%s 第 %d 处已被同锚点其他槽认领（冲突，本槽原样保留）"
                     % (phrase, occ, k))
            continue
        claims[si].append(local)
        claimed.add(local)
    # ② "all" 槽认领剩余全部（首个 all 生效；重复 all/无剩余=显式告警）
    all_taken = False
    for si, slot in slot_entries:
        occ = slot.get("anchor", {}).get("occurrence", 1)
        if occ != "all":
            continue
        value, _owner = _resolve_slot_value(slot, ctx, case_i, phrase)
        claims[si] = []
        if value is None:
            continue
        values[si] = value
        if all_taken:
            ctx.warn(u"槽 %r occurrence=\"all\" 已被同锚点其他 all 槽认领（冲突，本槽原样保留）"
                     % phrase)
            continue
        all_taken = True
        if total == 0:
            ctx.warn(u"槽 %r 全文档未命中任何可替换跨度（原样保留）" % phrase)
            continue
        rest = [i for i in range(total) if i not in claimed]
        if not rest:
            ctx.warn(u"槽 %r occurrence=\"all\" 无剩余可认领命中（全部被整数槽分区，本槽原样保留）"
                     % phrase)
            continue
        claims[si] = rest
        claimed.update(rest)
    # ③ 应用：块降序×段降序×段内降序（命中集合基于原文快照，坐标互不失效）
    applied = dict((si, 0) for si, _s in slot_entries)
    groups = {}   # type: Dict[Tuple[int, int, int], List[Tuple[int, str, Any]]]
    for hi, (xi, pa, pb, kind, payload) in enumerate(hits):
        groups.setdefault((xi, pa, pb), []).append((hi, kind, payload))
    for (xi, pa, pb), items in reversed(list(groups.items())):
        para_xml = xmls[xi][pa:pb]
        changed = False
        for hi, kind, payload in reversed(items):
            owner_si = None
            for si, lst in claims.items():
                if hi in lst:
                    owner_si = si
                    break
            if owner_si is None:
                continue   # 未被任何槽认领（无 all 槽且整数未覆盖=保留原文）
            para_xml, used = _replace_span_in_para(para_xml, kind, payload,
                                                   phrase, values[owner_si], ctx)
            if used:
                applied[owner_si] += 1
                changed = True
        if changed:
            xmls[xi] = xmls[xi][:pa] + para_xml + xmls[xi][pb:]
    return xmls, applied, total


def replace_text_slot(block_xml, slot, ctx, case_i=None, occ_offset=0):
    # type: (str, Dict[str, Any], Ctx, Optional[int], int) -> Tuple[str, int]
    """文本槽替换单槽入口（BUG-07：与共享锚点组共用计划-应用两阶段核——
    原文命中快照解析，序号不受本槽替换影响）。occurrence 语义：整数 k=
    扣除 occ_offset（此前宿主块已消耗命中数，CC-03 跨块口径）后的原文命中
    序第 k 处；"all"=全部剩余命中。返回 (新块 XML, 本块消耗命中数——供跨块
    occ_offset 累计)。"""
    match = str(slot.get("anchor", {}).get("match", ""))
    occ = slot.get("anchor", {}).get("occurrence", 1)
    new_xmls, applied, total = _plan_apply_text_group(
        [block_xml], [(0, slot)], match, ctx, case_i, {0: occ_offset})
    consumed = applied.get(0, 0)
    if consumed == 0 and occ != "all":
        # 跨块累计口径：本块命中数<序号需求时把本块全部命中计入偏移
        try:
            k = int(occ)
        except (TypeError, ValueError):
            k = 1
        consumed = min(max(k - occ_offset, 0), total)
    return new_xmls[0], consumed


def _replace_span_in_para(para_xml, kind, payload, match, value, ctx):
    # type: (str, str, Any, str, str, Ctx) -> Tuple[str, int]
    """段落内单命中替换（BUG-06 共用核：块级与 all 批量应用同走此核）；
    B3 合并被包装边界守卫拒绝（CC-05）时告警并返回原样（消耗 0）。"""
    runs = tdroox.iter_runs(para_xml)
    run_spans = [(r.start, r.end) for r in runs]
    if kind == "hl":
        new_para = tdroox.replace_span_with_single_run(
            para_xml, run_spans, payload["run_range"][0], payload["run_range"][1], value)
        if new_para is None:
            ctx.warn(u"槽 %r 高亮跨度跨超链接/书签等包装边界，合并拒绝"
                     u"（原样保留，防结构损坏 CC-05）" % match)
            return para_xml, 0
    else:
        new_para = tdroox.rewrite_runs_with_text(para_xml, run_spans, payload, value)
    return new_para, 1


def _find_all_spans(block_xml, match):
    # type: (str, str) -> List[Tuple[int, int, str, Any]]
    """块内全部与 match 等值的可替换跨度（文档序；枚举序与 _find_span 一致：
    每段 hl 优先于字面）——occurrence="all" 批量替换的定位面（BUG-06：
    命中集合基于原文一次收集，自后向前应用）。返回 [(pa, pb, kind, payload)]。"""
    out = []   # type: List[Tuple[int, int, str, Any]]
    for pa, pb in iter_paragraph_spans(block_xml):
        para = block_xml[pa:pb]
        if match not in tdroox.fragment_text(para):
            continue
        runs = tdroox.iter_runs(para)
        for sp in tdroox.merge_highlight_spans(runs):
            if sp["text"] == match and not sp["in_field"] and not sp["in_field_result"]:
                out.append((pa, pb, "hl", sp))
        for hit in tdroox.match_literal_in_runs(runs, match):
            out.append((pa, pb, "lit", hit))
    return out


def _find_span(block_xml, match, nth=0):
    # type: (str, str, int) -> Optional[Tuple[str, int, int, Any]]
    """块内按文档序定位第 nth（0 基）个与 match 等值的可替换跨度：优先高亮
    跨度（域外子跨度），其次非高亮字面序列（match_literal_in_runs 仅非高亮
    run——R-d 同源；CC-03 与校验器 occurrence 全文档序语义一致）。"""
    seen = 0
    for pa, pb in iter_paragraph_spans(block_xml):
        para = block_xml[pa:pb]
        if match not in tdroox.fragment_text(para):
            continue
        runs = tdroox.iter_runs(para)
        for sp in tdroox.merge_highlight_spans(runs):
            if sp["text"] == match and not sp["in_field"] and not sp["in_field_result"]:
                if seen == nth:
                    return ("hl", pa, pb, sp)
                seen += 1
        for hit in tdroox.match_literal_in_runs(runs, match):
            if seen == nth:
                return ("lit", pa, pb, hit)
            seen += 1
    return None


# ---------------------------------------------------------------------------
# M4 表格槽（C3-03 行组+vMerge；T-09 表头策略）
# ---------------------------------------------------------------------------

def process_table_slot(block_xml, slot, ctx, case_i=None):
    # type: (str, Dict[str, Any], Ctx, Optional[int]) -> Tuple[str, bool]
    """表格槽：本块即目标表（宿主块映射保证）。行组模板=成组复制/成组删除
    （vMerge restart 保持、continue 链随组，不留孤悬挂）；单行模板=行复制。
    列绑定 keep_literal 保留原文；值缺失→标缺+告警。表头高亮清理由全篇
    highlight_clear 收口统一完成（T-22）。"""
    tbl_span = _find_table_span(block_xml)
    if tbl_span is None:
        ctx.warn(u"表格槽未在本块命中表格（原样保留）")
        return block_xml, False
    ta, tb = tbl_span
    tbl = block_xml[ta:tb]
    row_spans = tdroox.child_spans(tbl, "w:tr")
    columns = slot.get("columns", [])
    row_group = slot.get("row_group")
    need = _bound_row_count(slot, ctx, case_i)
    # 【工况感知/O3】case_scope 槽矩阵叠加（cases[].tables[槽键]，槽键=
    # anchor.match）：逐格取值顺序=矩阵文本优先→列绑定→keep_literal 不动；
    # 行数语义=矩阵逻辑行数（B3 选项 a：case_scope 限定单行组模板，组数=
    # 行数）；无矩阵=None=与现状路径一致。不加 grow 枚举（B4 选项 a：引擎
    # 零消费 grow，行组增长复制源本就是末组 :721-726，Q4=A 现状已达）。
    matrix = _case_table_matrix(slot, ctx, case_i)
    if row_group is not None:
        merge_col = int(row_group.get("merge_col", 0))
        restart_row = int(row_group.get("restart_row", 1))
        groups = _detect_row_groups(tbl, row_spans, merge_col, restart_row)
        if not groups:
            ctx.warn(u"表格槽 %r 行组检测未命中（vMerge/restart_row 不符，原样保留）"
                     % str(slot.get("anchor", {}).get("match", "")))
            return block_xml, False
        g0_first = row_spans[groups[0][0]][0]
        g_last = row_spans[groups[-1][1] - 1][1]
        head_xml = tbl[:g0_first]
        tail_xml = tbl[g_last:]
        group_spans = [(row_spans[g0][0], row_spans[g1 - 1][1]) for (g0, g1) in groups]
        keep = max(0, min(need, len(groups)))
        pieces = []
        for g in range(keep):
            ga, gb = group_spans[g]
            pieces.append(_bind_group_cells(tbl[ga:gb], columns, ctx, case_i, g,
                                            merge_col, matrix))
        if need > len(groups):
            ga, gb = group_spans[-1]
            template_group = tbl[ga:gb]
            for g in range(len(groups), need):
                pieces.append(_bind_group_cells(template_group, columns, ctx, case_i, g,
                                                merge_col, matrix))
        new_tbl = head_xml + "".join(pieces) + tail_xml
    else:
        data_rows = slot.get("data_rows") or []
        if not data_rows or len(row_spans) <= max(data_rows):
            ctx.warn(u"表格槽 %r 数据行声明无效（data_rows 越界或缺失，原样保留）"
                     % str(slot.get("anchor", {}).get("match", "")))
            return block_xml, False
        first_dr, last_dr = min(data_rows), max(data_rows)
        head_xml = tbl[:row_spans[first_dr][0]]
        tail_xml = tbl[row_spans[last_dr][1]:]
        # 【3b 泛化配套 2026-11-19】复制源=首数据行（多行 data_rows 声明=样本
        # 行区域：区域整体被 need 个"首数据行"副本替换，其余样本行随区域弃用
        # ——改版模板表5 无 vMerge 单行组语义；单行声明（htsy 表7）切片与
        # 改前逐字节一致=零漂移）
        template_row = tbl[row_spans[first_dr][0]:row_spans[first_dr][1]]
        pieces = []
        for _g in range(need):
            pieces.append(_bind_row_cells(template_row, columns, ctx, case_i,
                                          matrix, _g))
        new_tbl = head_xml + "".join(pieces) + tail_xml
    return replace_sub(block_xml, ta, tb, new_tbl), True


def _case_table_matrix(slot, ctx, case_i):
    # type: (Dict[str, Any], Ctx, Optional[int]) -> Optional[Dict[str, Any]]
    """【O3/B3 选项 a】case_scope 槽的工况表格矩阵：cases[case_i-1].tables
    [槽键]（槽键=anchor.match），须含 rows 数组。非 case_scope/无实例上下文/
    无矩阵=返回 None（行数与取值路径全部回退现状）。"""
    if not slot.get("case_scope") or case_i is None:
        return None
    cases = ctx.dataset.get("cases") or []
    if case_i - 1 >= len(cases) or not isinstance(cases[case_i - 1], dict):
        return None
    tbl_map = cases[case_i - 1].get("tables")
    if not isinstance(tbl_map, dict):
        return None
    m = tbl_map.get(str((slot.get("anchor") or {}).get("match", "")))
    if isinstance(m, dict) and isinstance(m.get("rows"), list):
        return m
    return None


def _matrix_cell(matrix, r, col):
    # type: (Dict[str, Any], int, int) -> Optional[str]
    """【O3】矩阵格 rows[r][col]——col=物理格序（w:tc 序，非逻辑列）：
    digest table_meta.grid_span 与 GUI 渲染/dataset 回写两侧同源对齐。
    越界/None/空串=无覆盖（返回 None→回退列绑定/标缺）。"""
    rows = matrix.get("rows") or []
    if not isinstance(r, int) or r < 0 or r >= len(rows):
        return None
    row = rows[r]
    if not isinstance(row, list) or col < 0 or col >= len(row):
        return None
    v = row[col]
    if v is None or str(v) == "":
        return None
    return str(v)


def _bound_row_count(slot, ctx, case_i):
    # type: (Dict[str, Any], Ctx, Optional[int]) -> int
    m = _case_table_matrix(slot, ctx, case_i)
    if m is not None:
        # 【O3/B3 选项 a】case_scope 槽=矩阵逻辑行数（单行组模板下组数=行数，
        # 与行组分支 need 语义对齐；无矩阵回退 1 行现状）
        # 【两表加删行补丁 2026-11-19】行组槽（表8 形）矩阵行数例外撤销：GUI
        # 加行/删行=界面真源（FR-10 导出=界面数据），导出组数随矩阵行数增缩——
        # 加行超模板组数走既有末组复制机制（need>len(groups) 分支），删行=组数
        # 收缩（materials.name 列表元素 g 越界不再导出）。GUI 矩阵行数=可见行数
        # 同步写穿（deleted_rows 键引擎零消费），无误增组面。
        return len(m.get("rows") or [])
    for c in slot.get("columns", []) or []:
        b = str(c.get("bind", ""))
        v, _owner = ctx.resolve(b, case_i)
        if isinstance(v, list):
            return len(v)
    if any(str(c.get("bind", "")).startswith("case.") for c in slot.get("columns", []) or []):
        return 1   # 实例上下文：1 行
    return 1


def _detect_row_groups(tbl, row_spans, merge_col, restart_row):
    # type: (str, List[Tuple[int, int]], int, int) -> List[Tuple[int, int]]
    """行组检测：merge_col 单元格 vMerge=restart 开新组、continue 续组；
    restart_row 缺标记时按模板声明行号开组（C3-03 显式声明）。"""
    groups = []   # type: List[Tuple[int, int]]
    cur = None    # type: Optional[int]
    for ri, (ra, rb) in enumerate(row_spans):
        row = tbl[ra:rb]
        cells = tdroox.child_spans(row, "w:tc")
        vm = None
        if merge_col < len(cells):
            ca, cb = cells[merge_col]
            mm = re.search(r'<w:vMerge(?:\s+w:val="(\w+)")?\s*/>', row[ca:cb])
            vm = (mm.group(1) or "continue") if mm else None
        if ri == restart_row or vm == "restart":
            if cur is not None:
                groups.append((cur, ri))
            cur = ri
        elif vm is None:
            if cur is not None:
                groups.append((cur, ri))
                cur = None
    if cur is not None:
        groups.append((cur, len(row_spans)))
    return groups


def _bind_group_cells(grp, columns, ctx, case_i, g, merge_col, matrix=None):
    # type: (str, List[Dict[str, Any]], Ctx, Optional[int], int, int, Optional[Dict[str, Any]]) -> str
    """行组各列绑定（materials 第 g 元素）：值写入组首行对应格（merge 列写
    restart 格；其余数据列写首行格、续行格保持模板原样）。
    【O3/R1-F3】matrix 非空（case_scope 槽）时矩阵文本优先（rows[g][col]，物理格
    序）——keep_literal 列（未识别表头=自由格）同样先取矩阵格：非空=写入（GUI
    自由格可编辑写穿，FR-10 导出=界面数据），空/越界=保留模板原文（不标缺不
    告警）；None=现状路径逐字节一致。"""
    out = []
    pos = 0
    row_spans = tdroox.child_spans(grp, "w:tr")
    for ri, (ra, rb) in enumerate(row_spans):
        row = grp[ra:rb]
        if ri == 0:
            for c in columns:
                b = str(c.get("bind", ""))
                col = int(c.get("col", 0))
                value = None
                if matrix is not None:
                    # 【R1-F3】矩阵文本优先（含 keep_literal 列=自由格，GUI 可编辑
                    # 写穿矩阵——此前 keep_literal 在矩阵读取前 continue，编辑值
                    # 静默丢失；非空矩阵格=写入，空格=无覆盖）
                    value = _matrix_cell(matrix, g, col)
                if value is None:
                    if b == "keep_literal":
                        continue   # 无矩阵覆盖=保留模板原文（不标缺不告警，现状语义）
                    arr, _owner = ctx.resolve(b, case_i)
                    if isinstance(arr, list):
                        value = arr[g] if g < len(arr) else None
                    elif arr is not None:
                        # 【表8 工况化 2026-11-19】case.* 标量通道（表8 值列=
                        # case.results.stress_peak/reserve_factor，每工况标量）：
                        # 组首行格写该工况标量值（行组结构全局、组间同值=该工况
                        # 唯一采集峰值口径）；缺值走下方标缺链（"-"+"⚠"，C7 不编造）
                        value = arr
                if value is None:
                    ctx.warn(u"键 %r 无数据（表格标缺）" % b)
                    value = ctx.missing_text()
                cells = tdroox.child_spans(row, "w:tc")
                if col < len(cells):
                    ca, cb = cells[col]
                    row = replace_sub(row, ca, cb,
                                      _set_cell_text(row[ca:cb], str(value)))
        out.append(grp[pos:ra])
        out.append(row)
        pos = rb
    out.append(grp[pos:])
    return "".join(out)


def _bind_row_cells(row, columns, ctx, case_i, matrix=None, row_idx=0):
    # type: (str, List[Dict[str, Any]], Ctx, Optional[int], Optional[Dict[str, Any]], int) -> str
    """单行模板各格绑定（表7：case.* 实例键→实例值）。【O3/R1-F3】matrix 非空
    （case_scope 槽）时矩阵文本优先（rows[row_idx][ci]，物理格序）——keep_literal
    列（未识别表头=自由格）同样先取矩阵格：非空=写入（GUI 自由格可编辑写穿，
    FR-10 导出=界面数据），空/越界=保留模板原文；None=现状路径逐字节一致。"""
    case = None
    if case_i is not None:
        cases = ctx.dataset.get("cases") or []
        if case_i - 1 < len(cases):
            case = cases[case_i - 1]
    out = []
    pos = 0
    for ci, (ca, cb) in enumerate(tdroox.child_spans(row, "w:tc")):
        cell = row[ca:cb]
        new_cell = cell
        for c in columns:
            if int(c.get("col", -1)) == ci:
                b = str(c.get("bind", ""))
                value = None
                if matrix is not None:
                    # 【R1-F3】矩阵文本优先（含 keep_literal 列；此前 keep_literal
                    # 在矩阵读取前 break，编辑值静默丢失）
                    value = _matrix_cell(matrix, row_idx, ci)
                if value is None:
                    if b == "keep_literal":
                        break   # 无矩阵覆盖=保留模板原文（现状语义）
                    if b.startswith("case.") and case is not None:
                        node = case
                        value = case
                        for seg in b.split(".")[1:]:
                            if not isinstance(node, dict) or seg not in node:
                                value = None
                                break
                            node = node[seg]
                        value = node
                    else:
                        value, _owner = ctx.resolve(b, case_i)
                        # 【3b 泛化配套 2026-11-19】全局共享键列表值按行序取第
                        # row_idx 项（materials.name 行分发，行=材料；标量键
                        # 不受影响=htsy 表7 case.* 全标量零漂移）
                        if isinstance(value, list):
                            value = value[row_idx] \
                                if row_idx < len(value) else None
                if value is None:
                    if case is not None:
                        ctx.warn_case(str(case.get("name") or ""), b)
                    else:
                        ctx.warn(u"键 %r 无数据（表格标缺）" % b)
                    value = ctx.missing_text()
                new_cell = _set_cell_text(cell, str(value))
                break
        out.append(row[pos:ca])
        out.append(new_cell)
        pos = cb
    out.append(row[pos:])
    return "".join(out)


def _set_cell_text(cell, value):
    # type: (str, str) -> str
    """单元格写值：首个 w:t 承载新值（保留其 run/rPr），其余 w:t 清空；
    无 w:t 的空格→向首个段落注入纯文本 run（格式随段落样式）。"""
    found = [False]

    def _sub_first(m):
        # type: (Any) -> str
        if found[0]:
            return m.group(1) + m.group(2)
        found[0] = True
        return m.group(1) + tdroox.xml_escape(value) + m.group(2)

    out = re.sub(r"(<w:t[^>]*>)[^<]*(</w:t>)", _sub_first, cell)
    if found[0]:
        return out
    for pa, pb in tdroox.child_spans(cell, "w:p"):
        at = cell.rfind("</w:p>", pa, pb)
        if at < 0:
            continue
        run = '<w:r><w:t xml:space="preserve">%s</w:t></w:r>' % tdroox.xml_escape(value)
        return cell[:at] + run + cell[at:]
    return out


def _find_table_span(block_xml):
    # type: (str) -> Optional[Tuple[int, int]]
    for ta, tb in tdroox.child_spans(block_xml, "w:tbl"):
        return (ta, tb)
    return None


# ---------------------------------------------------------------------------
# M4 图片槽（三形态锚点 + 版心/格宽等比，FR-24/E7；A-06 媒体接力）
# ---------------------------------------------------------------------------

def _dyn_sub_letter(i):
    # type: (int) -> str
    """动态子图序号命名：0→a、1→b…25→z；≥26→s26 起（与 digest 形态2
    旧派生键 s%d 后备口径一致）。"""
    return chr(ord("a") + i) if i < 26 else "s%d" % (i + 1)


# 【补丁 2026-11-20：图片高度塌陷=细带（用户实测 2026-11-19）】根因：htsy
# 样式"文件正文"（styleId 44，图3/图4 题注锚段与失稳模态表锚点格段 pStyle
# 皆指向它）pPr 固定行距 <w:spacing w:line="440" w:lineRule="exact"/>——行内
# 图片在 Word/WPS 中被裁成一行高（440 twip≈0.78cm 细横带，宽全）；drawing
# extent cx/cy 数字本身按图片像素等比正确（导出件实读证），纯显示被裁。
_AUTOLINE_SP = '<w:spacing w:line="240" w:lineRule="auto"/>'


def _ppr_autoline(ppr):
    # type: (str) -> str
    """段落 pPr 行距归一单倍自动（w:line="240" w:lineRule="auto"）：直接格式
    压过样式面 spacing（exact 固定行距=细带根因）；已有 spacing 元素就地改
    line/lineRule 两属性（before/after 等其余属性原样保留），无则按 CT_PPr
    顺序插在 pStyle 之后（jc/ind/rPr 之前），无 pPr 视为传入空串补全。"""
    if not ppr.startswith("<w:pPr>"):
        return "<w:pPr>%s</w:pPr>" % _AUTOLINE_SP
    m = re.search(r"<w:spacing\b[^>]*/>", ppr)
    if m:
        sp = m.group(0)
        if 'w:line="' in sp:
            sp = re.sub(r'w:line="[^"]*"', 'w:line="240"', sp)
        else:
            sp = sp[:-2] + ' w:line="240"/>'
        if 'w:lineRule="' in sp:
            sp = re.sub(r'w:lineRule="[^"]*"', 'w:lineRule="auto"', sp)
        else:
            sp = sp[:-2] + ' w:lineRule="auto"/>'
        return ppr[:m.start()] + sp + ppr[m.end():]
    pm = re.search(r"<w:pStyle\b[^>]*/>", ppr)
    at = pm.end() if pm else len("<w:pPr>")
    return ppr[:at] + _AUTOLINE_SP + ppr[at:]


def _para_autoline(para):
    # type: (str) -> str
    """宿主段行距归一（细带修复）：有 pPr 就地补，无则紧随 <w:p…> 开标签
    注入 <w:pPr>（段落属性必须是段首子元素）。"""
    pm = re.search(r"<w:pPr>.*?</w:pPr>", para, re.S)
    if pm:
        return para[:pm.start()] + _ppr_autoline(pm.group(0)) + para[pm.end():]
    om = re.match(r"<w:p(?:\s[^>]*)?>", para)
    at = om.end() if om else 0
    return para[:at] + "<w:pPr>%s</w:pPr>" % _AUTOLINE_SP + para[at:]


def _split_pic_paras(host_para, pics, caps=None):
    # type: (str, List[str], Optional[List[str]]) -> Tuple[str, List[str]]
    """图组逐张独立成段（同段多图挤压面消除，2026-11-20 补丁）：首张注入
    宿主段（行距归一后），其余各张克隆宿主段 <w:p> 开标签+pPr（同样行距
    归一）成独立段。
    【补丁 2026-11-20：子图题注居中+编号前缀（用户实测 2026-11-19）】caps
    与 pics 等长对位（可为 None=无题注旧行为）：caps[i] 非空=第 i 张图所在
    段之后紧跟其独立居中题注段（jc=center+编号前缀，_sub_caption_para 形态）；
    空串=该子图零写入零漂移。返回（新宿主段 XML（含首图及其题注）, [后续独立
    段/题注段 XML…]）。"""
    at = host_para.rfind("</w:p>")
    host2 = _para_autoline(host_para[:at] + pics[0] + host_para[at:])
    if caps and caps[0]:
        host2 += caps[0]
    om = re.match(r"<w:p(?:\s[^>]*)?>", host_para)
    open_tag = om.group(0) if om else "<w:p>"
    pm = re.search(r"<w:pPr>.*?</w:pPr>", host_para, re.S)
    clone_ppr = _ppr_autoline(pm.group(0)) if pm \
        else "<w:pPr>%s</w:pPr>" % _AUTOLINE_SP
    extras = []
    for k, g in enumerate(pics[1:]):
        extras.append("%s%s%s</w:p>" % (open_tag, clone_ppr, g))
        if caps and caps[k + 1]:
            extras.append(caps[k + 1])
    return host2, extras


def _sub_caption_para(letter, cap):
    # type: (str, str) -> str
    """子图题注段（独立成段，2026-11-20 补丁：用户实测题注未居中/缺编号
    前缀——原实现为图后同段内联 run 无法独立居中）：pPr=单倍自动行距
    （与图段归一同口径，防样式面 exact 残留）+<w:jc w:val="center"/>（居中
    与模板图题风格一致）；文字=<字母>）<描述>（字母=_dyn_sub_letter 与图号
    后缀"图6a"同源小写序；全角右括号"）"与模板"（A）失稳模态…"风格一致；
    空描述不建段=零写入口径不变，调用方过滤）。"""
    return (u'<w:p><w:pPr>%s<w:jc w:val="center"/></w:pPr>'
            u'<w:r><w:t xml:space="preserve">%s）%s</w:t></w:r></w:p>'
            % (_AUTOLINE_SP, letter, tdroox.xml_escape(cap)))


# 【补丁 2026-11-20：图片插入位置至题注上方（用户实测 2026-11-19）】导出件
# 实读：图3/图4 首张图落题注段内（"图3 网格划分"段含 blip、"XXX图"/"."锚行
# 残留零图）——形态2 block_paragraph 宿主=块内末段，而 htsy 源模板该两块末段
# 恰为题注段（blk_054=[空书签段,"XXX图"锚行,题注]、blk_058=["."锚行,题注]，
# 模板原序=图行在前题注行在后）→ 图落题注段内/其后=题注下方。修复面=形态2
# 宿主定位通用化：题注段=块内含 SEQ 图 域指令段（Word 题注域通用判据，
# 不写死图号/容器）；题注段之前有先行段→宿主=其前最近非空文字段（占位锚行，
# 首张替换锚行文字、后续子图紧随、题注行保持图序列之后=源模板原序）；
# 题注段在块首/块内无题注段→维持旧末段行为（个别模板题注在前=不调换模板
# 原序；xxx/xxyyyx 空段锚点块零漂移）。
_SEQ_CAPTION_RE = re.compile(r"SEQ\s*(?:图|Figure|Fig)", re.I)


def _para_caption_seq(para):
    # type: (str) -> bool
    """题注段判据（通用，不写死图号/容器）：段内域指令（w:instrText 拼接）
    含 SEQ 图/Figure（Word 题注域 `SEQ 图 \* ARABIC` 通用形态；SEQ 表 等
    非图题注不命中）。"""
    instr = "".join(re.findall(r"<w:instrText[^>]*>([^<]*)</w:instrText>",
                               para))
    return bool(_SEQ_CAPTION_RE.search(instr))


def _clear_para_text(para):
    # type: (str) -> str
    """锚点占位行文字清空（保留 pPr/rPr/书签；调用方保证段内无域指令）：
    w:t 文本体清空、元素与属性保留（与形态1 占位字面清空同语义）；并去
    pPr 编号（numPr）——锚行被图替换后不得残留悬挂列表号。"""
    para = re.sub(r"(<w:t(?:\s[^>]*)?>)[^<]*(</w:t>)", r"\1\2", para)
    para = re.sub(r"<w:numPr>.*?</w:numPr>", "", para, flags=re.S)
    return para


def _block_image_row(block_xml, pms):
    # type: (str, List[Tuple[int, int]]) -> Tuple[int, bool]
    """形态2（block_paragraph）插图宿主段定位（返回 (段序号, 是否清文字)）：
    块内题注段=首个含 SEQ 图 域段；其之前有先行段→宿主=题注前最近非空文字
    段（跳过纯书签空段）=模板占位锚行（"XXX图"/"."等）；仅当锚行文字为
    占位形态（XXX 标记/纯标点/空）才清文字（非占位实文段保守不清）；锚行
    含域指令（fldChar/instrText）不清文字。题注段在块首（ci==0）或块内无
    题注段→返回块内文档序末段+不清（旧行为零漂移：题注在前模板维持原序、
    xxx/xxyyyx 空段锚点块原位）。"""
    ci = None
    for i, (pa, pb) in enumerate(pms):
        if _para_caption_seq(block_xml[pa:pb]):
            ci = i
            break
    if ci is None or ci == 0:
        return len(pms) - 1, False
    ai = ci - 1
    for j in range(ci - 1, -1, -1):
        if tdroox.fragment_text(block_xml[pms[j][0]:pms[j][1]]).strip():
            ai = j
            break
    seg = block_xml[pms[ai][0]:pms[ai][1]]
    if "<w:fldChar" in seg or "<w:instrText" in seg:
        return ai, False
    txt = tdroox.fragment_text(seg).strip()
    is_placeholder = (not txt) or ("XXX" in txt.upper()) \
        or not txt.strip(u".。·•*×xX…~－-—_　 ")
    return ai, is_placeholder


def _insert_dynamic_subs(block_xml, slot, anchor, bind, subs, ctx, registry,
                         box):
    # type: (str, Dict[str, Any], Dict[str, Any], str, List[Dict[str, Any]], Ctx, Optional[Any], Tuple[int, int]) -> Tuple[str, Optional[bool]]
    """【Q1 语义修订：动态子图 2026-11-19】动态子图槽连续插入：subs 条目
    逐张魔数+可解析尺寸双校验（与单图同口径 E7/BUG-02），无效子图跳过+
    告警（不落包不插）；有效子图按序各注册媒体关系、fit 版心/格宽等比缩放
    后生成 drawing run 插入锚点位置（表格坐标=首格段，空段坐标=段内；形态1
    =占位字面清空后段内）。
    【补丁 2026-11-20：图片高度塌陷=细带（用户实测 2026-11-19）】宿主段行距
    归一单倍自动（样式面 exact 固定行距会把行内图裁成一行高细带——extent
    数字本身正确，纯显示被裁）；且子图**每张独立成段**（首张入宿主段，其余
    克隆宿主 pPr 追加，消除同段多图挤压）。返回 (新 XML, True/False)
    ——None=无一可用子图，调用方落缺项链（与单图缺图口径一致）。
    【子图描述编辑 2026-11-19】【补丁 2026-11-20：题注居中+编号前缀（用户
    实测）】subs[i].caption 非空=该子图所在段之后**独立居中题注段**
    （_sub_caption_para：jc=center+文字=<字母>）<描述>，字母=当前编号
    a/b/c… 与图号后缀"图6a"同源；空 caption=零写入零漂移）——题注段落落位
    =模板该图号图片位置的题注语义（图下居中题注，与单图槽 image.<key>.caption
    独立题注槽互不影响；docPr 占位 id 仍由 M5 全篇重算，文本 run 无 id 不涉）。"""
    box_w, box_h = box
    cell_span = None   # type: Optional[Tuple[int, int]]
    if anchor.get("element") == "table":
        cell_span = _find_cell_span(block_xml, anchor)
        if cell_span is None:
            ctx.warn(u"图片槽 %r 表格坐标未命中（%s），动态子图未插入"
                     % (bind, anchor.get("cell")))
            return block_xml, None
        cell = block_xml[cell_span[0]:cell_span[1]]
        tcw = re.search(r"<w:tcW\b[^>]*/>", cell)
        if tcw:
            wv = re.search(r'w:w="(\d+)"', tcw.group(0))
            wt = re.search(r'w:type="(\w+)"', tcw.group(0))
            # CA-16 同口径：w="0"/type="auto" 不取格宽，回退版心宽
            if wv and int(wv.group(1)) > 0 and (not wt or wt.group(1) != "auto"):
                box_w = int(wv.group(1)) * tdroox.TWIP_TO_EMU
                box_h = box_w * 3
    pics = []
    caps = []   # 与 pics 等长对位：非空=该子图段后独立居中题注段（空描述=空串零写入）
    for si, sub in enumerate(subs):
        sp = str(sub.get("path") or "") if isinstance(sub, dict) else str(sub or "")
        if not sp or not os.path.isfile(sp):
            ctx.warn(u"图片槽 %r 子图 %s 缺图（%r），跳过"
                     % (bind, _dyn_sub_letter(si), sp))
            continue
        fmt, dims = tdroox.probe_image(sp)
        if fmt is None or fmt not in ("png", "jpeg", "bmp") or dims is None:
            ctx.warn(u"图片槽 %r 子图 %s 图片校验未过（%r），跳过（不落包不插入）"
                     % (bind, _dyn_sub_letter(si), sp))
            continue
        rid = registry.register(sp)[0] if registry is not None else "rIdImgX"
        cx, cy = tdroox.scaled_emu(dims[0], dims[1], box_w, box_h)
        piece = tdroox.picture_run_xml(rid, 0, cx, cy)
        # 【子图描述编辑 2026-11-19】【补丁 2026-11-20 题注居中+编号前缀】各自
        # 子图的题注独立成段随图写入（消费 Collector 发射的 subs[i].caption）；
        # 编号=当前序字母（重排由上游 subs 序承载，删 b 后 c 前缀同步变 b）；
        # 空描述=空串零写入
        cap = str(sub.get("caption") or "").strip() if isinstance(sub, dict) else ""
        caps.append(_sub_caption_para(_dyn_sub_letter(si), cap) if cap else "")
        pics.append(piece)
    if not pics:
        return block_xml, None
    if anchor.get("element") == "table":
        cell_span = _find_cell_span(block_xml, anchor)
        if cell_span is None:
            return block_xml, None
        ca, cb = cell_span
        cell = block_xml[ca:cb]
        pms = tdroox.child_spans(cell, "w:p")
        if not pms:
            return block_xml, None
        pa, pb = pms[0]
        para = cell[pa:pb]
        # 【补丁 2026-11-20 细带修复】宿主段行距归一（exact 裁剪根因）+首张
        # 入宿主段、其余各张独立段（同格追加，不再同段并排挤压）
        host2, extras = _split_pic_paras(para, pics, caps)
        new_cell = cell[:pa] + host2 + "".join(extras) + cell[pb:]
        return replace_sub(block_xml, ca, cb, new_cell), True
    if anchor.get("element") == "block_paragraph":
        # 【补丁 2026-11-20 图片落位至题注上方】宿主=题注段前占位锚行
        # （源模板原序图在上题注在下；末段兜底仅题注在块首/无题注段时走）
        pms = iter_paragraph_spans(block_xml)
        if not pms:
            return block_xml, None
        pi, clear_txt = _block_image_row(block_xml, pms)
        pa, pb = pms[pi]
        para = block_xml[pa:pb]
        if clear_txt:
            para = _clear_para_text(para)
        host2, extras = _split_pic_paras(para, pics, caps)
        return replace_sub(block_xml, pa, pb, host2 + "".join(extras)), True
    # 形态 1：占位段落文本——占位字面清为空（保留 rPr）+子图组注入该段
    target = _find_span(block_xml, str(anchor.get("match", "")))
    if target is None:
        ctx.warn(u"图片槽 %r 占位字面未命中（%r）" % (bind, anchor.get("match")))
        return block_xml, None
    _kind, pa, pb, payload = target
    para = block_xml[pa:pb]
    runs = tdroox.iter_runs(para)
    run_spans = [(r.start, r.end) for r in runs]
    if _kind == "hl":
        para2 = tdroox.replace_span_with_single_run(
            para, run_spans, payload["run_range"][0], payload["run_range"][1], "")
        if para2 is None:
            ctx.warn(u"图片槽 %r 高亮跨度跨包装边界，合并拒绝（原样保留 CC-05）" % bind)
            return block_xml, None
    else:
        para2 = tdroox.rewrite_runs_with_text(para, run_spans, payload, "")
    at = para2.rfind("</w:p>")
    # 【补丁 2026-11-20 细带修复】宿主段行距归一+首张入宿主段、其余各张
    # 独立段（克隆宿主段 pPr，图号段居中/样式随宿主）
    host2, extras = _split_pic_paras(para2, pics, caps)
    return replace_sub(block_xml, pa, pb, host2 + "".join(extras)), True


def process_image_slot(block_xml, slot, ctx, case_i=None, registry=None,
                       box=(tdroox.DEFAULT_BODY_WIDTH_EMU, tdroox.DEFAULT_BODY_WIDTH_EMU * 3)):
    # type: (str, Dict[str, Any], Ctx, Optional[int], Optional[Any], Tuple[int, int]) -> Tuple[str, bool]
    """形态1=占位段落文本（match：替换占位字面为图）；形态2=空段落坐标
    （block_paragraph：块即目标段——【补丁 2026-11-20 图片落位至题注上方】
    块内含 SEQ 图 域题注段且其前有占位锚行时宿主=题注前锚行（图在题注上方
    =源模板原序），末段仅题注在块首/无题注段时兜底零漂移）；形态3=表格坐标
    （table_match+cell：图入空单元格，caption_cell 子题注格不动——其高亮由
    收口清除）。缺图走
    missing_policy（形态1 dash=占位文本标缺；其余留空+告警）。图片文件先经
    魔数+可解析尺寸双校验（E7/BUG-02，C12-Q-03），不过=阻断该槽+区分文案
    告警，不落包不插 drawing。
    【Q1 语义修订：动态子图 2026-11-19】规则槽 subs="dynamic"（digest 合并
    产出的单一动态子图槽）：dataset images[] 条目 subs 数组（path+caption
    按 a/b/c… 序）在锚点位置**连续插入 N 张**（_insert_dynamic_subs）；
    0 张/全无效=按缺项策略（与单图口径一致）。无 subs 字段旧数据集=单图
    旧路径逐字节一致（零漂移锚）。"""
    anchor = slot.get("anchor") or {}
    bind = str(slot.get("bind", ""))
    value, owner = ctx.resolve(bind, case_i)
    size_policy = (slot.get("size") or {}).get("policy", "fit_section_width")
    # 【动态子图】分支先行：subs 非空→连续插入返回；无一可用→落缺项链
    # 【补丁 2026-11-20：图号位子图缺插+逐章同图（用户实测 2026-11-19）】触发面
    # 由"规则槽 subs="dynamic" 标记"扩为"标记声明 或 数据面该（键×工况）确有
    # subs 数组"——GUI 图号槽 2026-11-19 补丁起不再区分 digest 标记（figureNo
    # 槽一律动态行组，子图键 <key>#<序>[|case|<工况>] 归并 subs 发射），老容器
    # 规则面（htsy fig3/fig4 槽无标记）未随升级：引擎此前对无标记槽走单图路径
    # 消费孤儿子图桶兜底 path=首张子图→每锚点恰插 1 张（图3 截 4 张只落 1）、
    # pre 通配槽（fig4）逐工况章落同一张。数据面 subs 在=按子图序列连续插入
    # （消费面与发射面契约对齐）；无 subs 旧单图数据集/非图号槽走原单图路径
    # 逐字节一致（零漂移锚）。_bkey 缺段防御：bind 无键段时恒 []（同原查空语义）。
    _bkey = bind.split(".")[1] if bind.count(".") >= 2 else ""
    _subs = ctx.image_subs(_bkey, case_i) if _bkey else []
    if str(slot.get("subs") or "") == "dynamic" or _subs:
        if _subs:
            out, ok = _insert_dynamic_subs(block_xml, slot, anchor, bind,
                                           _subs, ctx, registry, box)
            if ok is not None:
                return out, ok
        # 0 张/全无效：value 通常缺→走下方缺项策略（口径与单图一致）
    if value is None or not os.path.isfile(str(value)):
        policy = _slot_policy(slot, ctx)   # FR-211 统一解析序（override>槽级>L5）
        if policy == "block_export":
            raise EngineError(u"图片槽 %r 缺图，缺项策略为“阻断导出”，已停止导出（%r）" % (bind, value))
        if owner:
            ctx.warn_case(owner, bind)
        else:
            # DX-07：内部字面 None 不直出（改用户说法）
            ctx.warn(u"图片槽 %r 无图（数据集未提供）" % bind
                     if value is None
                     else u"图片槽 %r 无图（%r）" % (bind, value))
        if policy == "dash_and_warn" and anchor.get("match"):
            return replace_text_slot(block_xml, slot, ctx, case_i)[0], False
        return block_xml, False
    path = str(value)
    # BUG-02/E7（C12-Q-03 口径）：魔数+可解析尺寸双校验（扩展名不作判据，
    # 首期 PNG/JPEG/BMP）；不过→阻断该槽+告警（文案区分），不落包不插
    # drawing，其余槽继续——绝不静默嵌入非图片字节
    fmt, dims = tdroox.probe_image(path)
    if fmt is None:
        reason = u"非图片字节"
    elif fmt not in ("png", "jpeg", "bmp"):
        reason = u"不支持的图片格式（%s，首期仅 PNG/JPEG/BMP）" % fmt
    elif dims is None:
        reason = u"图片格式（%s）头可识别但尺寸不可解析" % fmt
    else:
        reason = None
    if reason is not None:
        policy = _slot_policy(slot, ctx)   # FR-211 统一解析序（override>槽级>L5）
        if policy == "block_export":
            raise EngineError(u"图片槽 %r %s，缺项策略为“阻断导出”，已停止导出（%r）"
                              % (bind, reason, value))
        ctx.warn(u"图片槽 %r %s，已阻断该槽（不落包不插入），其余槽继续：%r"
                 % (bind, reason, value))
        if policy == "dash_and_warn" and anchor.get("match"):
            return replace_text_slot(block_xml, slot, ctx, case_i)[0], False
        return block_xml, False
    pw, ph = dims
    rid = registry.register(path)[0] if registry is not None else "rIdImgX"
    box_w, box_h = box
    if size_policy == "fit_cell":
        cell_span = _find_cell_span(block_xml, anchor)
        if cell_span is not None:
            cell = block_xml[cell_span[0]:cell_span[1]]
            tcw = re.search(r"<w:tcW\b[^>]*/>", cell)
            if tcw:
                wv = re.search(r'w:w="(\d+)"', tcw.group(0))
                wt = re.search(r'w:type="(\w+)"', tcw.group(0))
                # CA-16：w="0" 或 type="auto"（自适应列）不取格宽，回退版心宽
                if wv and int(wv.group(1)) > 0 and (not wt or wt.group(1) != "auto"):
                    box_w = int(wv.group(1)) * tdroox.TWIP_TO_EMU
                    box_h = box_w * 3
    cx, cy = tdroox.scaled_emu(pw, ph, box_w, box_h)
    pic = tdroox.picture_run_xml(rid, 0, cx, cy)   # docPr 占位，M5 全篇重算
    if anchor.get("element") == "table":
        cell_span = _find_cell_span(block_xml, anchor)
        if cell_span is None:
            ctx.warn(u"图片槽 %r 表格坐标未命中（%s）" % (bind, anchor.get("cell")))
            return block_xml, False
        ca, cb = cell_span
        cell = block_xml[ca:cb]
        pms = tdroox.child_spans(cell, "w:p")
        if not pms:
            return block_xml, False
        pa, pb = pms[0]
        para = cell[pa:pb]
        at = para.rfind("</w:p>")
        # 【补丁 2026-11-20 细带修复】单图同病同治：宿主段行距归一（样式面
        # exact 固定行距会把行内图裁成一行高细带，extent 数字本身正确）
        new_para = _para_autoline(para[:at] + pic + para[at:])
        return replace_sub(block_xml, ca, cb, replace_sub(cell, pa, pb, new_para)), True
    if anchor.get("element") == "block_paragraph":
        # 【补丁 2026-11-20 图片落位至题注上方】单图同口径：宿主=题注段前
        # 占位锚行（末段兜底仅题注在块首/无题注段时走，零漂移锚）
        pms = iter_paragraph_spans(block_xml)
        if not pms:
            return block_xml, False
        pi, clear_txt = _block_image_row(block_xml, pms)
        pa, pb = pms[pi]
        para = block_xml[pa:pb]
        if clear_txt:
            para = _clear_para_text(para)
        at = para.rfind("</w:p>")
        # 【补丁 2026-11-20 细带修复】单图宿主段行距归一（同细带根因）
        new_para = _para_autoline(para[:at] + pic + para[at:])
        return replace_sub(block_xml, pa, pb, new_para), True
    # 形态 1：占位段落文本——占位字面清为空（保留 rPr）+图注入该段
    target = _find_span(block_xml, str(anchor.get("match", "")))
    if target is None:
        ctx.warn(u"图片槽 %r 占位字面未命中（%r）" % (bind, anchor.get("match")))
        return block_xml, False
    _kind, pa, pb, payload = target
    para = block_xml[pa:pb]
    runs = tdroox.iter_runs(para)
    run_spans = [(r.start, r.end) for r in runs]
    if _kind == "hl":
        para2 = tdroox.replace_span_with_single_run(
            para, run_spans, payload["run_range"][0], payload["run_range"][1], "")
        if para2 is None:
            ctx.warn(u"图片槽 %r 高亮跨度跨包装边界，合并拒绝（原样保留 CC-05）" % bind)
            return block_xml, False
    else:
        para2 = tdroox.rewrite_runs_with_text(para, run_spans, payload, "")
    at = para2.rfind("</w:p>")
    # 【补丁 2026-11-20 细带修复】单图宿主段行距归一（同细带根因）
    para2 = _para_autoline(para2[:at] + pic + para2[at:])
    return replace_sub(block_xml, pa, pb, para2), True


def _find_cell_span(block_xml, anchor):
    # type: (str, Dict[str, Any]) -> Optional[Tuple[int, int]]
    phrase = str(anchor.get("table_match", ""))
    m = re.match(r"^r(\d+)c(\d+)$", str(anchor.get("cell", "")))
    if not m or not phrase:
        return None
    ri, ci = int(m.group(1)), int(m.group(2))
    for ta, tb in tdroox.child_spans(block_xml, "w:tbl"):
        tbl = block_xml[ta:tb]
        if phrase not in tdroox.fragment_text(tbl):
            continue
        rows = tdroox.child_spans(tbl, "w:tr")
        if ri >= len(rows):
            return None
        row = tbl[rows[ri][0]:rows[ri][1]]
        cells = tdroox.child_spans(row, "w:tc")
        if ci >= len(cells):
            return None
        return (ta + rows[ri][0] + cells[ci][0], ta + rows[ri][0] + cells[ci][1])
    return None


# ---------------------------------------------------------------------------
# M4 条件措辞槽（FR-26 + T-24/D-05 + C3-07 句内槽先于整句槽）
# ---------------------------------------------------------------------------

def render_conditional(block_xml, slot, ctx, case_i=None):
    # type: (str, Dict[str, Any], Ctx, Optional[int]) -> Tuple[str, bool]
    """判定键 null/无命中分支→整句替换为槽级 missing_text；命中分支→整句
    替换为分支文案（{manual_fields.project_subject} 等全限定键引用展开，
    H-14/C12-Q-01：裸键=校验期阻断，引擎严格作用域解析不做裸键回退）。"""
    phrase = str(slot.get("anchor", {}).get("match_prefix", ""))
    bind = str(slot.get("bind", ""))
    verdict, _owner = ctx.resolve(bind, case_i)
    text = None
    if verdict is not None:
        for br in slot.get("branches", []) or []:
            if _eval_when(str(br.get("when", "")), verdict):
                use = str(br.get("use", ""))
                branch_text, _o = ctx.resolve(use, case_i)
                if branch_text is None:
                    branch_text, _o = ctx.resolve("conclusion." + use, case_i)
                if isinstance(branch_text, str):
                    text = branch_text
                    break
    if text is None:
        text = str(slot.get("missing_text", u"（计算结果待补充）"))

    def _expand(m):
        # type: (Any) -> str
        v, _o = ctx.resolve(m.group(1), case_i)
        return str(v) if v is not None else m.group(0)
    text = re.sub(r"\{([A-Za-z0-9_.]+)\}", _expand, text)
    for pa, pb in iter_paragraph_spans(block_xml):
        para = block_xml[pa:pb]
        if tdroox.fragment_text(para).strip().startswith(phrase):
            found = [False]

            def _sub(m):
                # type: (Any) -> str
                if found[0]:
                    return m.group(1) + m.group(2)
                found[0] = True
                return m.group(1) + tdroox.xml_escape(text) + m.group(2)
            new_para = re.sub(r"(<w:t[^>]*>)[^<]*(</w:t>)", _sub, para)
            return replace_sub(block_xml, pa, pb, new_para), True
    ctx.warn(u"条件措辞槽锚点 %r 未命中段落" % phrase)
    return block_xml, False


def _eval_when(expr, verdict):
    # type: (str, Any) -> bool
    m = re.match(r"^\s*[A-Za-z0-9_.]+\s*(>=|<=|>|<|==)\s*(-?[\d.]+)\s*$", expr)
    if not m:
        return False
    op, num = m.group(1), float(m.group(2))
    try:
        v = float(verdict)
    except (TypeError, ValueError):
        return False
    # BUG-04：比较表键与正则捕获 op 严格一致（旧键 " >" 带前导空格永不命中，
    # 严格 ">" 静默落 missing_text）；>= 与 > 语义不得混用
    return {">": v > num, ">=": v >= num, "<": v < num,
            "<=": v <= num, "==": v == num}.get(op, False)


# ---------------------------------------------------------------------------
# M4 循环章实例化（C3-02 终审语义）
# ---------------------------------------------------------------------------

def instantiate_loop(blocks, loop_rule, slot_targets, ctx, registry, box):
    # type: (List[Dict[str, Any]], Dict[str, Any], Dict[int, List[str]], Ctx, Any, Tuple[int, int]) -> Tuple[List[Dict[str, Any]], List[int]]
    """按 02 §2.2 L3 重建模实例化（U-05 每工况完整章）。返回 (新块列表,
    loop 内槽序号列表)。①模板块=template_range 剔除 exclude_subsections；
    ②dead_chapters 整章废弃；③每工况深拷贝模板块 N 份；④literal_rewrite
    （跨 run 匹配+域回避 R-d）+题注隐式承接（R3-01）；⑤renumber K_i=5+i
    （renumber 先、literal 后——C3-02 执行序；子节连续重排 K_i.1/.2/.3；
    结论章=N+6 following_shift 仅 N>=1）；⑥书签唯一化+REF 指令同步改写+
    _GoBack 剥离（H-11）。"""
    from_h = loop_rule["template_range"]["from_heading"]
    to_h = loop_rule["template_range"]["to_before_heading"]
    start = end = None
    for i, b in enumerate(blocks):
        meta = b.get("meta") or {}
        if start is None and meta.get("is_heading") and meta.get("heading") == from_h:
            start = i
        elif start is not None and meta.get("is_heading") and meta.get("heading") == to_h:
            end = i
            break
    if start is None or end is None:
        raise EngineError(u"循环章范围声明无法解析（%s→%s），请重新提炼" % (from_h, to_h))
    # ① 死子节剔除区间（子节标题块→下一标题块前）
    excluded = set()
    for name in loop_rule["template_range"].get("exclude_subsections", []) or []:
        ei = None
        for i in range(start, end):
            meta = blocks[i].get("meta") or {}
            if (meta.get("is_subsection") or meta.get("is_heading")) \
                    and meta.get("heading") == name:
                ei = i
                break
        if ei is None:
            ctx.warn(u"exclude_subsections %r 未命中子节标题" % name)
            continue
        excluded.add(ei)
        j = ei + 1
        while j < end:
            meta2 = blocks[j].get("meta") or {}
            if meta2.get("is_subsection") or meta2.get("is_heading"):
                break
            excluded.add(j)
            j += 1
    template_idx = [i for i in range(start, end) if i not in excluded]
    range_ids = set(blocks[i]["id"] for i in template_idx)
    # 槽分区：目标块全部落在模板范围=loop 内槽；其余=全局槽
    internal_slots = []
    global_slots = []
    for si, ids in slot_targets.items():
        if ids and all(x in range_ids for x in ids):
            internal_slots.append(si)
        else:
            global_slots.append(si)
    # 子节序号表（连续重排：模板子节出现序 1..o——6.1/6.2/6.4→.1/.2/.3）
    sub_ordinal = {}
    o = 0
    for i in template_idx:
        if (blocks[i].get("meta") or {}).get("is_subsection"):
            o += 1
            sub_ordinal[i] = o
    cases = ctx.dataset.get("cases") or []
    n = len(cases)
    max_bm = _max_bookmark_id("".join(b["xml"] for b in blocks))
    # CA-12：模板范围内书签名集合——REF/PAGEREF 指令只对目标在范围内的改写
    range_bm_names = set()
    for i in template_idx:
        for bm in re.findall(r'<w:bookmarkStart w:id="\d+" w:name="([^"]+)"',
                             blocks[i]["xml"]):
            range_bm_names.add(bm)
    literal = ""
    for lr in loop_rule.get("literal_rewrite", []) or []:
        literal = str(lr.get("match", ""))
        break
    copies = []
    slot_applied = {}     # type: Dict[int, int]    # CC-11：loop 内槽命中计数（按实例累计）
    slot_value_seen = {}  # type: Dict[int, bool]  # CC-11：实例键是否有值（区分失配与缺项）
    # BUG-07：loop 内 text 槽按锚点短语分组（声明序），每实例副本内经计划-应用
    # 两阶段分区（共享锚点整数/all 混合声明互不错位）；非 text 槽维持逐槽应用
    internal_text_groups = []   # type: List[Tuple[str, List[int], List[int]]]  # (phrase, [si], host_ps)
    group_of_phrase = {}        # type: Dict[str, int]
    internal_non_text = []      # type: List[int]
    for si in internal_slots:
        slot = ctx.rules["slots"][si]
        if slot.get("kind") == "text":
            phrase = str((slot.get("anchor") or {}).get("match", ""))
            if phrase in group_of_phrase:
                internal_text_groups[group_of_phrase[phrase]][1].append(si)
            else:
                ids = slot_targets.get(si, [])
                ps = sorted(p for p, i in enumerate(template_idx)
                            if blocks[i]["id"] in ids)
                group_of_phrase[phrase] = len(internal_text_groups)
                internal_text_groups.append((phrase, [si], ps))
        else:
            internal_non_text.append(si)
    for ci, case in enumerate(cases, 1):
        k_i = 5 + ci   # ⑤ H-06 显式公式：K_i=5+i → 章号 6..N+5
        case_name = str(case.get("name") or u"")
        inst = []
        for p, i in enumerate(template_idx):
            xml = blocks[i]["xml"]
            meta = blocks[i].get("meta") or {}
            xml = _strip_cursor_bookmark(xml)          # ⑥ H-11
            if ci >= 2:
                xml, max_bm = _uniquify_bookmarks(xml, ci, max_bm)
                xml = _rewire_ref_instructions(xml, ci, range_bm_names, ctx,
                                               "%s_i%d" % (blocks[i]["id"], ci))
            if meta.get("is_heading"):
                xml = _renumber_leading_number(xml, str(k_i), number_pat=r"^(\d+)(\s)")
            if i in sub_ordinal:
                xml = _renumber_leading_number(
                    xml, "%d.%d" % (k_i, sub_ordinal[i]), number_pat=r"^(\d+\.\d+)")
            # ④ literal_rewrite（renumber 先、literal 后，作用于同段不同 run）
            xml = _literal_rewrite(xml, literal, case_name)
            # ④' 题注隐式承接：SEQ 题注段域后子跨度工况名改写（R3-01）
            xml = _caption_implicit(xml, literal, case_name)
            inst.append({"id": "%s_i%d" % (blocks[i]["id"], ci), "xml": xml,
                         "meta": meta})
        # 槽绑定（loop 内槽逐实例；slot 序号序=句内槽先于整句槽 C3-07）
        for phrase, sis, host_ps in internal_text_groups:
            for si in sis:
                if ctx.resolve(str(ctx.rules["slots"][si].get("bind", "")), ci)[0] is not None:
                    slot_value_seen[si] = True
            if not host_ps:
                continue
            xmls = [inst[p]["xml"] for p in host_ps]
            entries = [(si, ctx.rules["slots"][si]) for si in sis]
            new_xmls, applied, _total = _plan_apply_text_group(xmls, entries, phrase,
                                                               ctx, ci)
            for j, p in enumerate(host_ps):
                if new_xmls[j] != inst[p]["xml"]:
                    inst[p]["xml"] = new_xmls[j]
            for si in sis:
                slot_applied[si] = slot_applied.get(si, 0) + applied.get(si, 0)
        for si in internal_non_text:
            ids = slot_targets.get(si, [])
            slot = ctx.rules["slots"][si]
            for p, i in enumerate(template_idx):
                if blocks[i]["id"] in ids:
                    inst[p]["xml"], used = _apply_slot(inst[p]["xml"], slot, ctx, ci,
                                                       registry, box)
                    slot_applied[si] = slot_applied.get(si, 0) + (1 if used else 0)
                    break
        copies.append(inst)
    # CC-11：loop 内槽全实例零命中=降级告警（C3-07；仅在有值可写时——
    # 无值路径已由槽级缺项告警承担）
    for si in internal_slots:
        if slot_value_seen.get(si) and slot_applied.get(si, 0) == 0:
            slot = ctx.rules["slots"][si]
            ctx.warn(u"循环内槽 %r 全部实例未命中任何可替换跨度（原样保留，C3-07）"
                     % str((slot.get("anchor") or {}).get("match")
                           or (slot.get("anchor") or {}).get("match_prefix", "")))
    # ② dead_chapters 废弃（整章移除）
    dead = set()
    for name in loop_rule.get("dead_chapters", []) or []:
        for i, b in enumerate(blocks):
            meta = b.get("meta") or {}
            if meta.get("is_heading") and meta.get("heading") == name:
                dead.add(i)
                j = i + 1
                while j < len(blocks):
                    meta2 = blocks[j].get("meta") or {}
                    if meta2.get("is_heading"):
                        break
                    dead.add(j)
                    j += 1
    if dead:
        ctx.warn(u"死章废弃移除块：%s" % ", ".join(blocks[i]["id"] for i in sorted(dead)))
    prefix = [blocks[i] for i in range(0, start) if i not in dead]
    suffix = [blocks[i] for i in range(end, len(blocks)) if i not in dead]
    # ⑤ following_shift：loop 之后章标题字面重排（结论章=N+6；N=0 跳过——
    # 空数据导出基准②差异最小化）
    if n >= 1:
        suffix = _following_shift(suffix, n)
    new_blocks = prefix + [b for inst in copies for b in inst] + suffix
    return new_blocks, internal_slots


def _max_bookmark_id(xml):
    # type: (str) -> int
    ids = [int(x) for x in re.findall(r'<w:bookmark(?:Start|End) w:id="(\d+)"', xml)]
    return max(ids) if ids else 0


def _strip_cursor_bookmark(xml):
    # type: (str) -> str
    for m in re.finditer(r'<w:bookmarkStart w:id="(\d+)" w:name="_GoBack"\s*/>', xml):
        xml = tdroox.strip_bookmark_by_id(xml, m.group(1))
    return xml


def _uniquify_bookmarks(xml, ci, max_bm):
    # type: (str, int, int) -> Tuple[str, int]
    """⑥ 书签唯一化：w:name 加 _i 后缀；w:id 全局重编（自 max_bm+1 顺序分配，
    Start/End 按 id 配对同步改写）。"""
    id_map = {}   # type: Dict[str, str]
    mx = [max_bm]

    def _start(m):
        # type: (Any) -> str
        old = m.group(1)
        if old not in id_map:
            mx[0] += 1
            id_map[old] = str(mx[0])
        return '<w:bookmarkStart w:id="%s" w:name="%s_%d"' % (id_map[old], m.group(2), ci)

    xml = re.sub(r'<w:bookmarkStart w:id="(\d+)" w:name="([^"]+)"', _start, xml)

    def _end(m):
        # type: (Any) -> str
        return '<w:bookmarkEnd w:id="%s"' % id_map.get(m.group(1), m.group(1))

    xml = re.sub(r'<w:bookmarkEnd w:id="(\d+)"', _end, xml)
    return xml, mx[0]


def _rewire_ref_instructions(xml, ci, range_bm_names=None, ctx=None, blk_id=""):
    # type: (str, int, Optional[set], Optional[Ctx], str) -> str
    """⑥ REF 指令同步改写：REF <name> → REF <name>_<ci>（书签名后缀联动）。
    CA-12：①只改写目标书签落在循环模板块集内的指令（目标在范围外→保留原名
    +告警，防实例副本内悬空）；②正则加 (?<![A-Za-z_]) 词边界——PAGEREF 的
    "REF" 子串不再被连带命中。range_bm_names 缺省 None=不过滤（兼容旧直调
    形态，引擎主链恒传模板块书签集）。"""
    out = []
    pos = 0
    warned = set()   # type: set
    for m in re.finditer(r"(?<![A-Za-z_])((?:PAGEREF|REF)\s+)([A-Za-z_][A-Za-z0-9_]*)(\s)",
                         xml):
        name = m.group(2)
        if range_bm_names is not None and name not in range_bm_names:
            if ctx is not None and name not in warned:
                warned.add(name)
                ctx.warn(u"实例 %d 块 %s 的域指令目标书签 %r 不在循环模板块内，"
                         u"保留原名不改写（CA-12 防悬空）" % (ci, blk_id, name))
            continue
        if not name.endswith("_%d" % ci):
            out.append(xml[pos:m.start()])
            out.append("%s%s_%d%s" % (m.group(1), name, ci, m.group(3)))
            pos = m.end()
    out.append(xml[pos:])
    return "".join(out)


def _renumber_leading_number(xml, new_number, number_pat):
    # type: (str, str, str) -> str
    """前导编号改写（'6'/'6.1' 实测单 run，评审 3.2 终审确认机制可行）：
    段拼接文本匹配 number_pat→首个 w:t 承载新编号+其内余文，其余命中字符
    清空（跨 run 防御）。"""
    for pa, pb in iter_paragraph_spans(xml):
        para = xml[pa:pb]
        text = tdroox.fragment_text(para)
        m = re.match(number_pat, text)
        if not m:
            continue
        old_prefix = m.group(1)
        # 逐 w:t 消费旧编号字符：首个 w:t 承载新编号+其内余文，其余命中字符清空
        # （'6'/'6.1'/'12' 实测单 run——跨 run 为防御路径）
        take = [len(old_prefix)]
        first = [True]

        def _sub(mm):
            # type: (Any) -> str
            if take[0] <= 0:
                return mm.group(0)
            t = mm.group(2)
            erase = min(take[0], len(t))
            take[0] -= erase
            newt = (new_number if first[0] else "") + t[erase:]
            first[0] = False
            return mm.group(1) + tdroox.xml_escape(newt) + mm.group(3)
        para2 = re.sub(r"(<w:t[^>]*>)([^<]*)(</w:t>)", _sub, para)
        if take[0] > 0:
            continue   # 编号未完整落写（跨 run 异常形态，防御跳过）
        return replace_sub(xml, pa, pb, para2)
    return xml


def _literal_rewrite(xml, literal, case_name):
    # type: (str, str, str) -> str
    """④ 非高亮字面改写（R-d 域回避）：跨 run 拼接匹配（w:br/w:tab 与域体
    为边界）仅命中非高亮文本 run；命中 run 序列文本改写、run 结构与 rPr 保持。
    【BUG-303 单趟化 2026-11-20】旧实现"改一段→重扫→再改"（≤64 次循环）——
    实例工况名包含匹配字面（如"强度工况一"含"工况一"）时替换产物仍命中字面，
    级联再改写致章标题/TOC 缓存 61 重前缀增殖。单趟语义：各段全部命中按**原始
    段落**一次收集（重叠命中防御过滤=取左缘）、自右向左改写（前序命中坐标不受
    影响）、段间编辑自后向前回写（前段偏移不受影响）——替换结果不再参与匹配，
    无重扫循环=结构上不可级联（防递归护栏）；不含字面的常规工况名输出与旧实现
    逐字节一致（每命中恰改写一次）。"""
    if not literal or not case_name or literal == case_name:
        return xml
    edits = []   # type: List[Tuple[int, int, str]]   # (pa, pb, 改写后段落)
    for pa, pb in iter_paragraph_spans(xml):
        para = xml[pa:pb]
        if literal not in tdroox.fragment_text(para):
            continue
        runs = tdroox.iter_runs(para)
        hits = tdroox.match_literal_in_runs(runs, literal)
        if not hits:
            continue
        kept = _literal_hits_single_pass(runs, hits)
        run_spans = [(r.start, r.end) for r in runs]
        for hit in reversed(kept):
            para = tdroox.rewrite_runs_with_text(para, run_spans, hit, case_name)
        edits.append((pa, pb, para))
    for pa, pb, para in reversed(edits):
        xml = replace_sub(xml, pa, pb, para)
    return xml


def _literal_hits_single_pass(runs, hits):
    # type: (List[Any], List[Tuple[int, int, int, int]]) -> List[Tuple[int, int, int, int]]
    """BUG-303 防递归护栏配套：命中重叠过滤（段内拼接坐标系）。match_literal_
    in_runs 允许自重叠命中继续枚举（防御相接占位）——单趟改写下重叠命中按原始
    坐标自右向左应用会互相踩踏，防御性只留互不重叠集（同位取左缘）；常规模板
    字面（如"工况一"）不存在自重叠，本过滤恒空转=回归零漂移。"""
    seg_off = []   # 每 run 段内拼接文本起点（None=拼接边界 run：域体/高亮/无文本）
    base = 0
    for r in runs:
        if (r.fld is not None or r.instr is not None
                or not r.has_text or r.highlight):
            seg_off.append(None)
            base = 0
        else:
            seg_off.append(base)
            base += len(r.text)
    kept = []            # type: List[Tuple[int, int, int, int]]
    kept_end = -1        # 已收命中段内拼接终点（互斥下界）
    for hit in hits:
        i0 = hit[0]
        base0 = seg_off[i0]
        if base0 is None:
            continue     # 防御：匹配器不产边界 run 命中（恒不达）
        g0 = base0 + hit[2]
        if g0 < kept_end:
            continue     # 与已收命中重叠（自重叠字面防御）——丢弃取左缘
        kept.append(hit)
        kept_end = base0 + hit[3]
    return kept


def _caption_implicit(xml, literal, case_name):
    # type: (str, str, str) -> str
    """④' 题注隐式承接（R3-01/C3-01 R-b 同源）：含 SEQ 域且带高亮子跨度的
    题注段——域后子跨度文本中的字面工况名改写为实例工况名（fldChar/instrText
    结构保留；整段清高亮由收口统一完成）。"""
    if not literal or literal == case_name:
        return xml
    for pa, pb in iter_paragraph_spans(xml):
        para = xml[pa:pb]
        if "SEQ" not in para or literal not in tdroox.fragment_text(para):
            continue
        runs = tdroox.iter_runs(para)
        changed = False
        for sp in tdroox.merge_highlight_spans(runs):
            if sp["in_field"] or sp["in_field_result"] or literal not in sp["text"]:
                continue
            # 域外子跨度内字面→case_name：跨度内字符级改写（run 结构保持）
            run_lo, run_hi = sp["run_range"]
            seg_runs = runs[run_lo:run_hi + 1]
            seg_text = "".join(r.text for r in seg_runs)
            at = seg_text.find(literal)
            if at < 0:
                continue
            new_seg = seg_text[:at] + case_name + seg_text[at + len(literal):]
            run_spans_all = [(r.start, r.end) for r in runs]
            hit = (run_lo, run_hi, 0, len(seg_text))
            para = tdroox.rewrite_runs_with_text(para, run_spans_all, hit, new_seg)
            changed = True
            break
        if changed:
            xml = replace_sub(xml, pa, pb, para)
    return xml


def _apply_slot(xml, slot, ctx, case_i, registry, box, occ_offset=0):
    # type: (str, Dict[str, Any], Ctx, Optional[int], Any, Tuple[int, int], int) -> Tuple[str, int]
    """应用单槽，返回 (新 XML, 命中消耗数)——消耗数供 occurrence 全文档序
    语义（CC-03）与失配告警（CC-11）使用；非文本槽=1/0 表示是否生效。"""
    kind = slot.get("kind")
    if kind == "text":
        return replace_text_slot(xml, slot, ctx, case_i, occ_offset)
    if kind == "table":
        out, ok = process_table_slot(xml, slot, ctx, case_i)
        return out, (1 if ok else 0)
    if kind == "image":
        out, ok = process_image_slot(xml, slot, ctx, case_i, registry, box)
        return out, (1 if ok else 0)
    if kind == "conditional_text":
        out, ok = render_conditional(xml, slot, ctx, case_i)
        return out, (1 if ok else 0)
    return xml, 0   # ole=preserve（C8）：资产原样搬运，零动作


def _following_shift(blocks, n):
    # type: (List[Dict[str, Any]], int) -> List[Dict[str, Any]]
    """loop 之后章标题字面重排：首个后续章=N+6（K 末=5+n），逐章接续。
    仅作用 is_heading 章级块（前导数字实测单 run）。"""
    next_no = 5 + n + 1
    out = list(blocks)
    for k, b in enumerate(out):
        meta = b.get("meta") or {}
        if not meta.get("is_heading"):
            continue
        out[k] = {"id": b["id"], "xml": _renumber_leading_number(
            b["xml"], str(next_no), number_pat=r"^(\d+)(\s)"), "meta": meta}
        next_no += 1
    return out


# ---------------------------------------------------------------------------
# 槽→宿主块定位（B4：容器模板块唯一命中语义）
# ---------------------------------------------------------------------------

def build_slot_targets(rules, blocks):
    # type: (Dict[str, Any], List[Dict[str, Any]]) -> Dict[int, List[str]]
    """槽锚点→宿主块 id 表：文本/图片形态1=字面命中块；表格槽=题注字面块→
    其后首个表块（或表内文本直接命中）；图片表格坐标=table_match 命中表块；
    图片空段坐标=anchor.block；条件措辞=前缀命中块；ole=ProgID 所在块。"""
    targets = {}   # type: Dict[int, List[str]]
    for si, slot in enumerate(rules.get("slots", [])):
        kind = slot.get("kind")
        anchor = slot.get("anchor") or {}
        ids = []   # type: List[str]
        if kind in ("text",) or (kind == "image" and anchor.get("match")):
            phrase = str(anchor.get("match", ""))
            ids = [b["id"] for b in blocks if phrase and phrase in tdroox.fragment_text(b["xml"])]
        elif kind == "table":
            phrase = str(anchor.get("match", ""))
            cap_at = None
            for i, b in enumerate(blocks):
                if phrase and phrase in tdroox.fragment_text(b["xml"]):
                    cap_at = i
                    if (b.get("meta") or {}).get("kind") == "table":
                        ids = [b["id"]]
                        break
            if cap_at is not None and not ids:
                for j in range(cap_at + 1, len(blocks)):
                    if (blocks[j].get("meta") or {}).get("kind") == "table":
                        ids = [blocks[j]["id"]]
                        break
        elif kind == "image" and anchor.get("element") == "table":
            phrase = str(anchor.get("table_match", ""))
            for b in blocks:
                if (b.get("meta") or {}).get("kind") == "table" \
                        and phrase in tdroox.fragment_text(b["xml"]):
                    ids.append(b["id"])
        elif kind == "image" and anchor.get("element") == "block_paragraph":
            ids = [str(anchor.get("block", ""))]
        elif kind == "conditional_text":
            phrase = str(anchor.get("match_prefix", ""))
            ids = [b["id"] for b in blocks
                   if phrase and tdroox.fragment_text(b["xml"]).strip().startswith(phrase)]
        elif kind == "ole":
            pid = str(anchor.get("ole_prog_id", ""))
            ids = [b["id"] for b in blocks if pid and pid in b["xml"]]
        targets[si] = ids
    return targets


# ---------------------------------------------------------------------------
# M4 主装配
# ---------------------------------------------------------------------------

def assemble(con, dataset):
    # type: (Container, Dict[str, Any]) -> Tuple[List[Dict[str, Any]], Ctx, Any]
    """M4：循环章实例化（含 loop 内槽绑定）→全局槽→全篇清高亮收口。"""
    ctx = Ctx(dataset, con.rules)
    source_names = [con.store_to_source.get(s, s) for s in con.store_bytes.keys()]
    doc_rels = (con.store_bytes.get("assets/rels/document.xml.rels") or b"").decode("utf-8")
    if "</Relationships>" not in doc_rels:
        # CC-02：精简包可无 document.xml.rels——以合法空根初始化（登记媒体/
        # 图片关系时照常续号追加）
        doc_rels = ('<Relationships xmlns="http://schemas.openxmlformats.org'
                    '/package/2006/relationships"></Relationships>')
    registry = tdroox.MediaRegistry(
        source_names,
        doc_rels,
        con.manifest.get("content_types", ""),
        media_dir="word/media/")
    sections = con.index.get("sections") or []
    sect = sections[-1] if sections else {}
    margins = sect.get("margins") or [1418, 1055, 2608, 2325]
    sectpr = ('<w:pgSz w:w="%d" w:h="%d"/>'
              '<w:pgMar w:top="%d" w:right="%d" w:bottom="%d" w:left="%d"/>') % (
        sect.get("sect_width", 11906), sect.get("sect_height", 16838),
        margins[0] if len(margins) > 0 else 1418,
        margins[1] if len(margins) > 1 else 1055,
        margins[2] if len(margins) > 2 else 2608,
        margins[3] if len(margins) > 3 else 2325)
    box = (tdroox.body_width_emu(sectpr), tdroox.body_width_emu(sectpr) * 3)
    blocks = list(con.blocks)
    slot_targets = build_slot_targets(con.rules, blocks)
    all_internal = []
    for lp in con.rules.get("loop_chapters", []) or []:
        blocks, internal = instantiate_loop(blocks, lp, slot_targets, ctx,
                                            registry, box)
        all_internal.extend(internal)
    # 全局槽（目标块在 loop 外）：句内槽先于整句槽=slot 声明序（C3-07）。
    # BUG-07：text 槽按锚点短语分组（声明序），组内共享锚点经计划-应用两阶段
    # 在原文命中快照上一次性分区（整数=第 k 命中、all=剩余全部、越界=显式
    # 告警不静默）；非 text 槽维持逐槽应用（自带失配/缺项告警）。
    # 应用严格按槽声明序推进（text 组在其首成员处触发一次）——XXX 句内槽先于
    # 整句条件措辞槽等跨 kind 相对序不得改变
    text_groups = []          # type: List[List[int]]  # 组内槽 si（声明序）
    group_of_phrase = {}      # type: Dict[str, int]
    for si, slot in enumerate(con.rules.get("slots", [])):
        if si in all_internal:
            continue
        if slot.get("kind") != "text":
            continue
        phrase = str((slot.get("anchor") or {}).get("match", ""))
        if phrase in group_of_phrase:
            text_groups[group_of_phrase[phrase]].append(si)
        else:
            group_of_phrase[phrase] = len(text_groups)
            text_groups.append([si])
    applied_groups = set()    # type: set
    for si, slot in enumerate(con.rules.get("slots", [])):
        if si in all_internal:
            continue
        kind = slot.get("kind")
        if kind == "ole":
            continue   # preserve：零动作
        if kind == "text":
            phrase = str((slot.get("anchor") or {}).get("match", ""))
            gi = group_of_phrase[phrase]
            if gi in applied_groups:
                continue   # 同组后续槽已随首成员一次分区应用
            applied_groups.add(gi)
            host_ids = set()
            for sj in text_groups[gi]:
                host_ids.update(slot_targets.get(sj, []))
            host_ks = [k for k, b in enumerate(blocks) if b["id"] in host_ids]
            if not host_ks:
                continue
            xmls = [blocks[k]["xml"] for k in host_ks]
            entries = [(sj, con.rules["slots"][sj]) for sj in text_groups[gi]]
            new_xmls, _applied, _total = _plan_apply_text_group(xmls, entries, phrase,
                                                                ctx, None)
            for j, k in enumerate(host_ks):
                if new_xmls[j] != blocks[k]["xml"]:
                    blocks[k] = {"id": blocks[k]["id"], "xml": new_xmls[j],
                                 "meta": blocks[k].get("meta")}
            # CC-11/C3-07 失配告警已由 _plan_apply_text_group 内部按槽显式发出
            # （越界/冲突/零命中，仅在有值可写时——无值路径由槽级缺项告警承担）
        else:
            for k, b in enumerate(blocks):
                if b["id"] not in slot_targets.get(si, []):
                    continue
                xml2, _used = _apply_slot(b["xml"], slot, ctx, None, registry, box)
                if xml2 != b["xml"]:
                    blocks[k] = {"id": blocks[k]["id"], "xml": xml2,
                                 "meta": blocks[k].get("meta")}
    # 全篇清高亮收口（highlight_clear：run rPr 与段落标记 rPr 双处，T-22）
    for k, b in enumerate(blocks):
        xml2 = tdroox.clear_highlight_xml(b["xml"])
        if xml2 != b["xml"]:
            blocks[k] = {"id": b["id"], "xml": xml2, "meta": b.get("meta")}
    return blocks, ctx, registry


# ---------------------------------------------------------------------------
# M5 打包与域处理
# ---------------------------------------------------------------------------

def rewrite_seq_caches(body):
    # type: (str) -> Tuple[str, Dict[str, int]]
    """SEQ 域结果缓存按文档序重算（B7/M5：F9 之前缓存无重复编号且与实例序
    一致）。TOC 缓存 PAGEREF 豁免（C3-08）。"""
    token = re.compile(r'<w:fldChar w:fldCharType="(begin|separate|end)"[^>]*/>'
                       r"|<w:instrText[^>]*>([^<]*)</w:instrText>")
    pieces = []   # type: List[Tuple[int, int, str]]
    depth = []    # type: List[Dict[str, Any]]
    counters = {}  # type: Dict[str, int]
    for m in token.finditer(body):
        if m.group(1):
            kind = m.group(1)
            if kind == "begin":
                depth.append({"instr": "", "sep": None})
            elif kind == "separate":
                if depth:
                    depth[-1]["sep"] = m.end()
            elif kind == "end":
                if depth:
                    f = depth.pop()
                    if f["sep"] is not None and f["instr"].strip().startswith("SEQ"):
                        words = f["instr"].strip().split()
                        name = words[1] if len(words) > 1 else "SEQ"
                        counters[name] = counters.get(name, 0) + 1
                        pieces.append((f["sep"], m.start(), str(counters[name])))
        else:
            if depth:
                depth[-1]["instr"] += (m.group(2) or "")
    # 单趟自右向左拼装（CC-10：逐片 `out[:start]+…+out[end:]` 为 O(片数×全长)
    # 字节复制热点；本文本切片均为域内小块，O(N) 拼装语义不变）
    out = body
    last = len(body)
    buf = []
    for start, end, new in sorted(pieces, key=lambda x: -x[0]):
        seg = out[start:end]
        found = [False]

        def _sub(mm):
            # type: (Any) -> str
            if found[0]:
                return mm.group(1) + mm.group(2)
            found[0] = True
            return mm.group(1) + tdroox.xml_escape(new) + mm.group(2)
        buf.append(out[end:last])
        buf.append(re.sub(r"(<w:t[^>]*>)[^<]*(</w:t>)", _sub, seg))
        last = start
    buf.append(out[:last])
    return "".join(reversed(buf)), counters


def rewrite_ref_caches(body):
    # type: (str) -> str
    """REF 域缓存尾数联动（B7）：REF 目标书签所在题注段的 SEQ 缓存新值→
    REF 缓存尾随数字替换（"表7"→"表4"）；无数字形态原样保留（F9 自愈）。
    CC-10：SEQ 缓存定位走排序位置表+bisect、段界判定走段落终点表+bisect、
    SEQ 缓存探测窗口限幅——消除 O(REF×SEQ) 线性扫描与全文切片热点；
    替换单趟自右向左拼装。语义与原实现逐字一致。"""
    bm_pos = {}   # type: Dict[str, int]
    for m in re.finditer(r'<w:bookmarkStart w:id="\d+" w:name="([^"]+)"', body):
        bm_pos.setdefault(m.group(1), m.start())
    # SEQ 缓存数字位置表（rewrite_seq_caches 已先行执行——值为新值；探测窗口
    # 限幅 3000 字符，避免逐 instrText 切片全文）
    seq_at = []   # type: List[Tuple[int, str]]
    for m in re.finditer(r'<w:instrText[^>]*>([^<]*)</w:instrText>', body):
        instr = (m.group(1) or "").strip()
        if not instr.startswith("SEQ"):
            continue
        seg = body[m.end():m.end() + 3000]
        em = re.search(r'<w:fldChar w:fldCharType="separate"[^>]*/>', seg)
        if not em:
            continue
        cache = body[m.end() + em.end():m.end() + em.end() + 3000]
        tm = re.search(r"(<w:t[^>]*>)([^<]*)</w:t>", cache)
        if tm:
            seq_at.append((m.end() + em.end() + tm.start(2),
                           instr.split()[1] if len(instr.split()) > 1 else ""))
    seq_positions = sorted(sp for sp, _name in seq_at)
    para_ends = sorted(m.end() for m in re.finditer(r"</w:p>", body))
    pieces = []   # type: List[Tuple[int, int, str]]
    token = re.compile(r'<w:fldChar w:fldCharType="(begin|separate|end)"[^>]*/>'
                       r"|<w:instrText[^>]*>([^<]*)</w:instrText>")
    depth = []   # type: List[Dict[str, Any]]
    for m in token.finditer(body):
        if m.group(1) == "begin":
            depth.append({"instr": "", "sep": None})
        elif m.group(1) == "separate":
            if depth:
                depth[-1]["sep"] = m.end()
        elif m.group(1) == "end":
            if depth:
                f = depth.pop()
                if f["sep"] is None or not f["instr"].strip().startswith("REF"):
                    continue
                words = f["instr"].strip().split()
                target = words[1] if len(words) > 1 else ""
                pos = bm_pos.get(target)
                if pos is None:
                    continue
                # 书签之后首个 SEQ 缓存（原线性扫描→bisect；语义=同段首个）
                si = bisect.bisect_right(seq_positions, pos)
                sv = None
                if si < len(seq_positions):
                    sp = seq_positions[si]
                    # pos..sp 之间出现段界（</w:p>）→目标段无同段 SEQ
                    pi = bisect.bisect_right(para_ends, pos)
                    if pi < len(para_ends) and para_ends[pi] < sp:
                        sv = None
                    else:
                        sv = sp
                if sv is None:
                    continue
                seg = body[f["sep"]:m.start()]
                tm = None
                for tmm in re.finditer(r"(<w:t[^>]*>)([^<]*)(</w:t>)", seg):
                    tm = tmm
                if tm is None or not re.search(r"\d+$", tm.group(2)):
                    continue
                new_tail = re.sub(r"\d+$", lambda _m: body[sv:sv + 8].split("<")[0], tm.group(2))
                s = f["sep"] + tm.start(2)
                pieces.append((s, s + len(tm.group(2)), new_tail))
        else:
            if depth:
                depth[-1]["instr"] += (m.group(2) or "")
    out = body
    last = len(body)
    buf = []
    for start, end, new in sorted(pieces, key=lambda x: -x[0]):
        buf.append(out[end:last])
        buf.append(tdroox.xml_escape(new))
        last = start
    buf.append(out[:last])
    buf.reverse()
    return "".join(buf)


def package_doc(con, blocks, registry, dataset):
    # type: (Container, List[Dict[str, Any]], Any, Dict[str, Any]) -> Dict[str, bytes]
    """M5：资产化部件逐字节落包+document.xml 重组+docPr 重算+SEQ/REF 缓存
    改写+TOC 置 dirty（空数据豁免）+媒体接力+收尾 rels Target 复核。"""
    parts = {}   # type: Dict[str, bytes]
    for store, data in con.store_bytes.items():
        src = con.store_to_source.get(store)
        if not src or store.startswith("assets/content/"):
            continue   # content（块/index）经 document.xml 重组落包
        parts[src] = data
    body = "".join(b["xml"] for b in blocks)
    doc = (con.manifest.get("document_xml_prefix", "") + "<w:body>" + body
           + "</w:body>" + con.manifest.get("document_xml_suffix", "</w:document>"))
    seq = [0]

    def _renum(m):
        # type: (Any) -> str
        seq[0] += 1
        return '<wp:docPr id="%d"' % seq[0]
    doc = re.sub(r'<wp:docPr id="\d+"', _renum, doc)
    doc, _counters = rewrite_seq_caches(doc)
    doc = rewrite_ref_caches(doc)
    parts["word/document.xml"] = doc.encode("utf-8")
    parts["word/_rels/document.xml.rels"] = registry.rels_xml.encode("utf-8")
    parts["[Content_Types].xml"] = registry.content_types.encode("utf-8")
    parts["_rels/.rels"] = con.manifest.get("package_rels", "").encode("utf-8")
    # TOC 置 dirty（R4 双态口径：空数据导出不注入，settings.xml 保持逐字节一致）
    if len(dataset.get("cases") or []) > 0 and "word/settings.xml" in parts:
        settings = parts["word/settings.xml"].decode("utf-8")
        if "<w:updateFields" not in settings:
            m = re.search(r"<w:settings\b[^>]*>", settings)
            if m:
                settings = settings[:m.end()] + '<w:updateFields w:val="true"/>' + settings[m.end():]
                parts["word/settings.xml"] = settings.encode("utf-8")
    parts.update(registry.drain_media())
    # 收尾：全 rels Target 在包内存在复核（T-01-③，悬空=阻断）
    missing = []
    xml = parts.get("word/_rels/document.xml.rels", b"").decode("utf-8")
    for m in re.finditer(r'<Relationship\b([^>]*)/>', xml):
        attrs = m.group(1)
        if 'TargetMode="External"' in attrs:
            continue
        tm = re.search(r'\bTarget="([^"]+)"', attrs)
        if not tm:
            continue
        t = tm.group(1).replace("\\", "/").lstrip("/")
        full = posixpath.normpath(t if t.startswith("word/") else "word/" + t)
        if full not in parts:
            missing.append(t)
    if missing:
        raise EngineError(u"输出文件内部链接不完整（引用缺失，已中止导出）：%s" % "; ".join(missing[:5]))
    # 输出侧 sanity 收口（CC-04/CC-05/CC-09 共用兜底面，E5 结构性损坏阻断）：
    # document.xml 落包前 expat 解析自检（任何手术引入的畸形=拒载零产出，
    # rc 如实反映失败）；[Content_Types].xml 必须非空且可解析。
    for part_name, data in (("word/document.xml", parts.get("word/document.xml", b"")),
                            ("[Content_Types].xml", parts.get("[Content_Types].xml", b""))):
        if not data.strip():
            raise EngineError(u"输出包关键部件 %s 为空（结构性损坏，阻断）" % part_name)
        parser = expat.ParserCreate()
        try:
            parser.Parse(data, True)
        except expat.ExpatError as e:
            raise EngineError(u"输出文件 %s 结构性损坏（XML 格式自检未通过，已中止）：%s"
                              % (part_name, e))
    return parts


# ---------------------------------------------------------------------------
# finish_atomic（T-13/A-01 无 pre-delete；C3-09 文案映射）
# ---------------------------------------------------------------------------

def finish_atomic(tmp_path, out_path):
    # type: (str, str) -> None
    try:
        os.replace(tmp_path, out_path)
    except PermissionError:
        _cleanup(tmp_path)
        # DX-18：与向导定版占用文案同句式骨架（同一用户心智一种说法）
        raise EngineError(u"输出文件正被占用或为只读（可能已在 Word 中打开，"
                          u"或带有只读属性），请解除占用/只读后重试：%s" % out_path)
    except OSError as e:
        _cleanup(tmp_path)
        if e.errno == 28:   # ENOSPC
            raise EngineError(u"磁盘空间不足：%s" % out_path)
        raise EngineError(u"输出目录不可写或路径无效（含 >260 字符长路径）：%s" % out_path)


def _cleanup(tmp_path):
    # type: (str) -> None
    try:
        if os.path.exists(tmp_path):
            os.remove(tmp_path)
    except OSError:
        pass


# ---------------------------------------------------------------------------
# --compare 试导出比对（T-10：基准①②自动 diff+残留计数；③④⑤人工清单）
# ---------------------------------------------------------------------------

def compare_with_source(out_docx, src_docx, report_dir):
    # type: (str, str, str) -> Dict[str, Any]
    report = {"ok": True, "checks": []}   # type: Dict[str, Any]
    src = tdroox.read_package(src_docx)
    out = tdroox.read_package(out_docx)
    byte_diff = []
    for n in sorted(set(src.keys()) & set(out.keys())):
        if n in ("word/document.xml", "word/settings.xml"):
            continue   # document.xml=变换本体；settings=updateFields 注入件
        if src[n] != out[n]:
            byte_diff.append(n)
    report["checks"].append({"name": u"基准①/②资产部件逐字节一致",
                             "ok": not byte_diff,
                             "detail": byte_diff or u"全部一致"})
    if byte_diff:
        report["ok"] = False
    src_body = re.search(r"<w:body>(.*)</w:body>",
                         src["word/document.xml"].decode("utf-8"), re.S).group(1)
    out_body = re.search(r"<w:body>(.*)</w:body>",
                         out["word/document.xml"].decode("utf-8"), re.S).group(1)
    sc = tdroox.top_level_children(src_body)
    oc = tdroox.top_level_children(out_body)
    # 前缀/后缀对齐（索引对位在循环块删除后会整体位移——先对齐公共前缀与
    # 公共后缀，中段=循环区间删除/占位差异区，供人工核对）
    na, nb = len(sc), len(oc)

    def frag(body, ch, i):
        # type: (str, List[Tuple[str, int, int]], int) -> str
        return body[ch[i][1]:ch[i][2]]
    pa = 0
    while pa < min(na, nb) and frag(src_body, sc, pa) == frag(out_body, oc, pa):
        pa += 1
    sb = 0
    while sb < min(na, nb) - pa and frag(src_body, sc, na - 1 - sb) == frag(out_body, oc, nb - 1 - sb):
        sb += 1
    mid_src = [tdroox.fragment_text(frag(src_body, sc, i))[:40]
               for i in range(pa, na - sb)]
    mid_out = [tdroox.fragment_text(frag(out_body, oc, i))[:40]
               for i in range(pa, nb - sb)]
    report["checks"].append({
        "name": u"基准②document.xml 前缀/后缀对齐 diff（差异限占位/循环/插入位置）",
        "src_blocks": na, "out_blocks": nb,
        "prefix_equal_blocks": pa, "suffix_equal_blocks": sb,
        "mid_src_removed_count": len(mid_src), "mid_out_added_count": len(mid_out),
        "mid_src_texts": mid_src[:40], "mid_out_texts": mid_out[:40],
        "manual_review": u"前缀/后缀逐字节相等；中段=循环区间删除/占位替换/插入位置，"
                         u"请人工核对 mid_src/mid_out 文本清单",
    })
    hl_out = len(re.findall(r'w:highlight[^>]*w:val="yellow"',
                            out["word/document.xml"].decode("utf-8")))
    report["checks"].append({"name": u"基准③高亮残留=0（run+段落标记双处）",
                             "ok": hl_out == 0, "count": hl_out})
    if hl_out:
        report["ok"] = False
    fld_out = len(re.findall(r'<w:fldChar w:fldCharType="begin"',
                             out["word/document.xml"].decode("utf-8")))
    fld_src = len(re.findall(r'<w:fldChar w:fldCharType="begin"',
                             src["word/document.xml"].decode("utf-8")))
    instr_out = len(re.findall(r"<w:instrText", out["word/document.xml"].decode("utf-8")))
    report["checks"].append({"name": u"R-e 域结构 fldChar 计数（源/出）",
                             "src_fldchar": fld_src, "out_fldchar": fld_out,
                             "out_instrtext": instr_out,
                             "note": u"实例化后=38+(N-1)×域增量；空数据=28（模板块域移除）"})
    sect_out = re.findall(r"<w:sectPr.*?</w:sectPr>",
                          out["word/document.xml"].decode("utf-8"), re.S)
    hf = [re.findall(r'<w:(?:header|footer)Reference w:type="(\w+)" r:id="(rId\d+)"/>', s)
          for s in sect_out]
    report["checks"].append({"name": u"FR-33 sectPr 数与头脚引用映射",
                             "sectPr": len(sect_out), "refs": hf})
    report["manual_checklist"] = [
        u"④Word 2016+/WPS 双开：打开无修复对话框；F9 全域刷新后 SEQ 连续/REF 正确/TOC 页码正确",
        u"⑤FR-25 断言：每实例章标题字面=K_i+实例工况名；子节=K_i.1/.2/.3 逐值；"
        u"_Ref 书签逐实例唯一化且 REF 指令同步；输出包无 _GoBack 多副本",
    ]
    if not os.path.isdir(report_dir):
        os.makedirs(report_dir)
    with io.open(os.path.join(report_dir, "compare_report.json"), "w",
                 encoding="utf-8") as f:
        f.write(json.dumps(report, ensure_ascii=False, indent=1))
    return report


# ---------------------------------------------------------------------------
# 主流程
# ---------------------------------------------------------------------------

def _reject_nonfinite_constant(name):
    # type: (str) -> float
    """CC-12：json 解析钩子——NaN/Infinity/-Infinity 字面=数据集非法（可读
    文案阻断），不得静默落文档。"""
    raise ValueError(u"数据集含非有限数值常量 %r（NaN/Infinity 不落文档，"
                     u"请改写为 null 或合法数值）" % name)


def _finite_float(text):
    # type: (str) -> float
    """CC-12：1e400 等溢出字面解析为 inf 一并拒绝（与 parse_constant 同口径）。"""
    v = float(text)
    if not math.isfinite(v):
        raise ValueError(u"数据集含非有限数值 %s（NaN/Infinity 不落文档）" % text)
    return v


def _aggregate_warnings(warnings):
    # type: (List[str]) -> List[str]
    """DX-07：同文告警聚合（保持首现顺序，重复项附同款次数）"""
    order = []   # type: List[str]
    counts = {}  # type: Dict[str, int]
    for w in warnings:
        if w in counts:
            counts[w] += 1
        else:
            counts[w] = 1
            order.append(w)
    return [w if counts[w] == 1 else u"%s（同款告警共 %d 次）" % (w, counts[w])
            for w in order]


def _check_dataset_shape(dataset):
    # type: (Dict[str, Any]) -> None
    """数据集形状预检（CC-16：cases/materials/images 元素必须为对象——可读
    文案取代裸 AttributeError；CC-10：cases 数量上限）。
    抛 EngineError（由调用方 emit_failed 结构化输出）。"""
    cases = dataset.get("cases")
    if cases is not None:
        if not isinstance(cases, list):
            raise EngineError(u"数据集 cases 必须为数组（实测 %s）"
                              % type(cases).__name__)
        for i, c in enumerate(cases):
            if not isinstance(c, dict):
                raise EngineError(u"数据集 cases[%d] 必须为对象（实测 %s）"
                                  % (i, type(c).__name__))
        if len(cases) > MAX_CASES:
            raise EngineError(u"数据集工况数 %d 超上限 %d（工况越多导出耗时增长越快"
                              u"，会超出界面等待上限；请拆分项目或分批导出）"
                              % (len(cases), MAX_CASES))
    mats = dataset.get("materials")
    if mats is not None:
        if not isinstance(mats, list):
            raise EngineError(u"数据集 materials 必须为数组")
        for i, m in enumerate(mats):
            if not isinstance(m, dict):
                raise EngineError(u"数据集 materials[%d] 必须为对象" % i)
    imgs = dataset.get("images")
    if imgs is not None:
        if not isinstance(imgs, list):
            raise EngineError(u"数据集 images 必须为数组")
        for i, g in enumerate(imgs):
            if not isinstance(g, dict):
                raise EngineError(u"数据集 images[%d] 必须为对象" % i)


def main(argv):
    # type: (List[str]) -> int
    compare_src = None
    compare_dir = None
    args = []   # type: List[str]
    i = 0
    while i < len(argv):
        if argv[i] == "--compare" and i + 2 <= len(argv) - 1:
            compare_src, compare_dir = argv[i + 1], argv[i + 2]
            i += 3
            continue
        args.append(argv[i])
        i += 1
    if len(args) != 3:
        sys.stderr.write(u"usage: tdr_engine.py <container.rtdoc> <dataset.json> "
                         u"<output.docx> [--compare <src.docx> <report_dir>]\n"
                         u"退出码：0=成功，1=失败（详见输出），2=用法错误\n")
        return 2
    container_path, dataset_path, out_path = args
    tmp_path = out_path + ".tdr_tmp%d" % os.getpid()
    # DX-06：输出路径为目录=显式定位（不再误报"被打开/将被覆盖"）
    if os.path.isdir(out_path):
        _cleanup(tmp_path)
        emit_failed(u"输出路径是目录，请指定 .docx 文件路径：%s" % out_path)
        sys.stderr.write(u"[error] 输出路径是目录，请指定 .docx 文件路径：%s\n" % out_path)
        return 1
    try:
        with io.open(dataset_path, "r", encoding="utf-8") as f:
            dataset = json.load(f, parse_constant=_reject_nonfinite_constant,
                                parse_float=_finite_float)
        if not isinstance(dataset, dict):
            raise EngineError(u"数据集顶层必须是 JSON 对象")
        _check_dataset_shape(dataset)
    except EngineError as e:
        # CC-13：数据集非法也必须发结构化 failed 行（旧实现裸 raise 冒出 main）
        _cleanup(tmp_path)
        emit_failed(e.msg, e.errors, getattr(e, "details", None))
        sys.stderr.write(u"[error] %s\n" % e.msg)
        return 1
    except ValueError as e:
        emit_failed(u"数据集 JSON 非法：%s" % e)
        sys.stderr.write(u"[error] 数据集 JSON 非法：%s\n" % e)
        return 1
    except OSError as e:
        # DX-02：数据集文件缺失/不可读给可读文案（不再 JSON failed 行后裸 traceback）
        msg = u"数据集文件读取失败：%s（%s；请确认文件存在且可读）" % (dataset_path, e)
        emit_failed(msg)
        sys.stderr.write(u"[error] %s\n" % msg)
        return 1
    except Exception as e:
        emit_failed(u"数据集 JSON 读取失败：%s" % e)
        sys.stderr.write(traceback.format_exc())
        return 1
    try:
        emit_stage("verify", 5, u"容器校验开始")
        con = load_and_verify_container(container_path, dataset)
        emit_stage("load", 15, u"容器已装载（部件 %d，块 %d）"
                   % (len(con.store_bytes), len(con.blocks)))
        emit_stage("locate", 30, u"槽锚点定位完成（唯一命中语义已核）")
        blocks, ctx, registry = assemble(con, dataset)
        emit_stage("transform", 55, u"装配与结构变换完成（块 %d）" % len(blocks))
        parts = package_doc(con, blocks, registry, dataset)
        try:
            with io.open(tmp_path, "wb") as f:
                f.write(b"")   # 输出目录试写预检（C-06/T-19 前置）
        except OSError as e:
            # CA-09：长路径/无权限等试写失败走 C-06 承诺映射（不再落"引擎内部错误"）
            raise EngineError(u"输出目录不可写或路径无效（含 >260 字符长路径）：%s（%s）"
                              % (out_path, e))
        tdroox.write_package(parts, tmp_path)
        # DX-06：pack 阶段改"正在写盘"（旧"打包完成"与随后写盘失败矛盾）
        emit_stage("pack", 85, u"正在写盘（部件 %d）" % len(parts))
        # DX-06："将被覆盖"提示移至写盘前（失败路径不再出现误导性覆盖预告）
        if os.path.exists(out_path):
            sys.stderr.write(u"[warn] 输出文件已存在，将被覆盖：%s\n" % out_path)
        finish_atomic(tmp_path, out_path)
        # 告警汇总（T-22/D-22：按工况聚合 1 条+明细键列表；FR-35 良性告警仍判成功）
        # DX-07：同文告警聚合计数（消除 ×6 重复刷屏）；工况明细按数据集顺序
        warns = _aggregate_warnings(ctx.warnings)
        case_order = {}
        for _ci, _case in enumerate(dataset.get("cases") or []):
            _nm = str(_case.get("name") or "")
            if _nm not in case_order:
                case_order[_nm] = _ci
        for case_name in sorted(ctx.case_warnings.keys(),
                                key=lambda n: (case_order.get(n, 1 << 30), n)):
            warns.append(u"工况 %s 缺项：%s" % (case_name, ", ".join(ctx.case_warnings[case_name])))
        emit_stage("done", 100, u"导出完成：%s%s"
                   % (out_path, ("；告警 %d 条" % len(warns)) if warns else ""))
        for w in warns[:50]:
            sys.stderr.write(u"[warn] %s\n" % w)
        if compare_src:
            rep = compare_with_source(out_path, compare_src, compare_dir or ".")
            sys.stderr.write(u"[compare] ok=%s（报告 %s/compare_report.json）\n"
                             % (rep["ok"], compare_dir or "."))
        return 0
    except EngineError as e:
        _cleanup(tmp_path)
        emit_failed(e.msg, e.errors, getattr(e, "details", None))
        sys.stderr.write(u"[error] %s\n" % e.msg)
        for er in e.errors:
            sys.stderr.write(u"  - %s\n" % er)
        # 【向导校验文案人话化 2026-11-19】排障技术串回 stderr 日志（CLI/负例
        # 判据面不丢实现细节）；GUI 试导出只解析 stdout JSON-lines（msg/errors
        # 人话通道）不受影响
        for dt in getattr(e, "details", None) or []:
            sys.stderr.write(u"  [detail] %s\n" % dt)
        return 1
    except Exception as e:
        _cleanup(tmp_path)
        emit_failed(u"引擎内部错误：%s" % e)
        sys.stderr.write(traceback.format_exc())
        return 1


if __name__ == "__main__":
    sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8")
    sys.stderr = io.TextIOWrapper(sys.stderr.buffer, encoding="utf-8")
    sys.exit(main(sys.argv[1:]))
