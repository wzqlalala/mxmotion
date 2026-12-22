# -*- coding: utf-8 -*-
"""
MxSim.Motion 内嵌 Python 3.7+ 多体动力学命令流模块（兼容 Win7 SP1 / Win10 / Win11）

通过 ctypes 零 ABI 耦合调用进程内已加载的 MxExt_Motion.dll 导出接口：
  - mxMotionPyInvoke(const char* requestJsonUtf8) -> const char*
  - mxMotionPyFree(const char* responseUtf8)

既可在软件底部命令行直接调用（如 `mxmotion.info()`、`mxmotion.solve()`），
也可在「自动化 → 脚本控制台」或无界面命令 `MxMotion.exe --motion-run-py script.py` 中
编写完整 Python 控制流（for/if/函数/numpy）进行参数化建模、批量求解与结果提取。
"""

from __future__ import print_function

import base64
import builtins
import contextlib
import ctypes
import io
import json
import os
import platform
import sys
import traceback

_DLL = None
_INVOKE = None
_FREE = None


def _ensure_dll():
    """延迟绑定进程内已加载的 MxExt_Motion.dll，避免启动顺序依赖。"""
    global _DLL, _INVOKE, _FREE
    if _INVOKE is not None and _FREE is not None:
        return

    system = platform.system()
    if system == "Windows":
        kernel32 = ctypes.windll.kernel32
        kernel32.GetModuleHandleW.argtypes = [ctypes.c_wchar_p]
        kernel32.GetModuleHandleW.restype = ctypes.c_void_p

        lib = None
        for name in ("MxExt_Motion.dll", "MxExt_Motiond.dll"):
            if kernel32.GetModuleHandleW(name):
                lib = ctypes.CDLL(name)
                break
        if lib is None:
            # 回退到当前可执行文件所在目录查找
            exe_dir = os.path.dirname(os.path.abspath(sys.executable))
            for cand_dir in (exe_dir, os.path.dirname(exe_dir)):
                for name in ("MxExt_Motion.dll", "MxExt_Motiond.dll"):
                    full = os.path.join(cand_dir, name)
                    if os.path.isfile(full):
                        lib = ctypes.CDLL(full)
                        break
                if lib is not None:
                    break
        if lib is None:
            raise RuntimeError("MxExt_Motion.dll 尚未加载，请在 MxSim.Motion 进程内调用 mxmotion 模块。")
    else:
        lib = ctypes.CDLL("libMxExt_Motion.so")

    invoke_fn = lib.mxMotionPyInvoke
    invoke_fn.argtypes = [ctypes.c_char_p]
    invoke_fn.restype = ctypes.c_void_p

    free_fn = lib.mxMotionPyFree
    free_fn.argtypes = [ctypes.c_void_p]
    free_fn.restype = None

    _DLL = lib
    _INVOKE = invoke_fn
    _FREE = free_fn


def invoke(cmd, args=None):
    """底层 JSON-RPC 调用入口，返回 C++ 返回载荷中的 data 字段。"""
    _ensure_dll()
    payload = json.dumps({"cmd": str(cmd), "args": args or {}}, ensure_ascii=False).encode("utf-8")
    raw_ptr = _INVOKE(payload)
    if not raw_ptr:
        raise RuntimeError("mxMotionPyInvoke 返回空指针（命令：%s）" % cmd)
    try:
        raw_bytes = ctypes.cast(raw_ptr, ctypes.c_char_p).value
        text = raw_bytes.decode("utf-8", errors="replace") if raw_bytes else "{}"
    finally:
        _FREE(raw_ptr)

    resp = json.loads(text)
    if not resp.get("ok", False):
        raise RuntimeError(resp.get("error") or ("命令执行失败: %s" % cmd))
    return resp.get("data")


# ==================== 基础信息与模型 I/O ====================

def info():
    """查询当前活动多体模型概览（模型 ID、各类实体数量、已求解方案等）。"""
    return invoke("info")


def import_json(path, new_model=False):
    """导入 .motion.json 运动数据文件；new_model=True 时先新建空视口模型。"""
    return invoke("import_json", {"path": str(path), "newModel": bool(new_model)})


def export_json(path):
    """将当前活动多体模型导出为 .motion.json 文件。"""
    return invoke("export_json", {"path": str(path)})


def refresh_ui():
    """刷新模型树与三维视口符号显示。"""
    return invoke("refresh_ui")


# ==================== 实体增删改查 ====================

def list_entities(collection):
    """列出指定集合（如 bodies / joints / springs / drives / contacts / vectorForces / sensors / scenarios）中的全部实体。"""
    return invoke("list_entities", {"collection": str(collection)})


def get_entity(collection, entity_id):
    """获取指定集合中某 ID 实体的完整 JSON 字典。"""
    return invoke("get_entity", {"collection": str(collection), "id": int(entity_id)})


def get_param(collection, entity_id, field):
    """读取指定实体的单个参数字段。"""
    return invoke("get_param", {
        "collection": str(collection),
        "id": int(entity_id),
        "field": str(field),
    })


def set_param(collection, entity_id, field, value):
    """修改指定实体的参数字段（自动校验物理合法性并同步界面与模型树）。"""
    return invoke("set_param", {
        "collection": str(collection),
        "id": int(entity_id),
        "field": str(field),
        "value": value,
    })


def add_entity(collection, data):
    """向指定集合新增实体（未提供 id/name 时自动分配），返回 {'id': int, 'entity': dict}。"""
    if not isinstance(data, dict):
        raise TypeError("data 必须为 dict")
    return invoke("add_entity", {"collection": str(collection), "data": data})


def delete_entity(collection, entity_id):
    """删除指定集合中的实体并刷新模型树。"""
    return invoke("delete_entity", {"collection": str(collection), "id": int(entity_id)})


# 常用实体快捷创建函数（基于 add_entity，所有参数与 .motion.json Schema 一致）

def add_body(name, mass=1.0, is_fixed=False, position=None, **kwargs):
    data = {"name": str(name), "mass": float(mass), "isFixed": bool(is_fixed)}
    if position is not None:
        data["position"] = [float(x) for x in position]
    data.update(kwargs)
    return add_entity("bodies", data)


def add_joint(name, joint_type, action_body_id, base_body_id, origin=None, axis=None, **kwargs):
    data = {
        "name": str(name),
        "type": str(joint_type),
        "actionBodyId": int(action_body_id),
        "baseBodyId": int(base_body_id),
    }
    if origin is not None:
        data["origin"] = [float(x) for x in origin]
    if axis is not None:
        data["axis"] = [float(x) for x in axis]
    data.update(kwargs)
    return add_entity("joints", data)


def add_spring(name, action_body_id, base_body_id, stiffness=100.0, damping=1.0, **kwargs):
    data = {
        "name": str(name),
        "actionBodyId": int(action_body_id),
        "baseBodyId": int(base_body_id),
        "stiffness": float(stiffness),
        "damping": float(damping),
    }
    data.update(kwargs)
    return add_entity("springs", data)


def add_drive(name, joint_id, drive_type="Velocity", expression="0", **kwargs):
    data = {
        "name": str(name),
        "jointId": int(joint_id),
        "type": str(drive_type),
        "expression": str(expression),
    }
    data.update(kwargs)
    return add_entity("drives", data)


def _vec3_obj(val):
    """将三维坐标/方向统一转换为 {x, y, z} 字典，匹配 NativeMotionDocument 严格校验。"""
    if isinstance(val, dict):
        return {
            "x": float(val.get("x", 0.0)),
            "y": float(val.get("y", 0.0)),
            "z": float(val.get("z", 0.0)),
        }
    seq = list(val)
    return {
        "x": float(seq[0]) if len(seq) > 0 else 0.0,
        "y": float(seq[1]) if len(seq) > 1 else 0.0,
        "z": float(seq[2]) if len(seq) > 2 else 0.0,
    }


def add_tension_cable(name, body_i_id, body_j_id, local_i=None, local_j=None,
                      stiffness=500.0, preload_mode="PreloadForce", preload_force=20.0, **kwargs):
    """创建只拉绳索（支持自由长度/初始预张力双模式）。"""
    data = {
        "name": str(name),
        "bodyIId": int(body_i_id),
        "bodyJId": int(body_j_id),
        "stiffness": float(stiffness),
        "preloadMode": str(preload_mode),
        "preloadForce": float(preload_force),
    }
    if local_i is not None:
        data["localI"] = _vec3_obj(local_i)
    if local_j is not None:
        data["localJ"] = _vec3_obj(local_j)
    data.update(kwargs)
    return add_entity("tensionCables", data)


def add_flexible_cable(name, body_i_id, body_j_id, local_i, local_j,
                       formulation="CorotationalBeam", element_count=12, **kwargs):
    """创建物理柔性线缆（共旋梁/ANCF索单元，支持Arch/Waypoints及曲率自适应离散）。"""
    data = {
        "name": str(name),
        "bodyIId": int(body_i_id),
        "bodyJId": int(body_j_id),
        "localI": _vec3_obj(local_i),
        "localJ": _vec3_obj(local_j),
        "formulation": str(formulation),
        "elementCount": int(element_count),
    }
    data.update(kwargs)
    return add_entity("flexibleCables", data)


def add_pulley_cable(name, body_i_id, body_j_id, local_i, local_j, pulleys,
                     stiffness=500.0, tension_mode="CapstanFriction", **kwargs):
    """创建多滑轮绕绳拉索（支持切点追踪与欧拉绞盘摩擦）。"""
    norm_pulleys = []
    for p in list(pulleys):
        po = dict(p)
        if "center" in po:
            po["center"] = _vec3_obj(po["center"])
        if "axis" in po:
            po["axis"] = _vec3_obj(po["axis"])
        norm_pulleys.append(po)
    data = {
        "name": str(name),
        "bodyIId": int(body_i_id),
        "bodyJId": int(body_j_id),
        "localI": _vec3_obj(local_i),
        "localJ": _vec3_obj(local_j),
        "pulleys": norm_pulleys,
        "stiffness": float(stiffness),
        "tensionMode": str(tension_mode),
    }
    data.update(kwargs)
    return add_entity("pulleyCables", data)


def add_scenario(name, end_time=1.0, step_size=0.01, analysis_type="Dynamic", gravity=None, **kwargs):
    data = {
        "name": str(name),
        "endTime": float(end_time),
        "stepSize": float(step_size),
        "analysisType": str(analysis_type),
    }
    if gravity is not None:
        data["gravity"] = [float(x) for x in gravity]
    data.update(kwargs)
    return add_entity("scenarios", data)


# ==================== 求解、通道读取与后处理导出 ====================

def clone_scenario(base_id, analysis_type="Dynamic", name="派生工况"):
    """基于已有求解方案克隆派生新工况，返回 {'id': newId, 'name': finalName}。"""
    return invoke("clone_scenario", {
        "baseId": int(base_id),
        "analysisType": str(analysis_type),
        "name": str(name),
    })


def solve(scenario_id=None):
    """执行求解；scenario_id 为 None 或 <=0 时依次求解当前模型全部方案。"""
    sid = 0 if scenario_id is None else int(scenario_id)
    return invoke("solve", {"scenarioId": sid})


def list_channels(scenario_id=1):
    """列出指定已求解方案的全部结果通道。"""
    return invoke("list_channels", {"scenarioId": int(scenario_id)})


def get_channel(scenario_id, query, include_series=True):
    """按通道名/子串/sourceType:id:variable 读取结果曲线与统计指标（min/max/absPeak/mean/rms/peakToPeak/final）。"""
    return invoke("get_channel", {
        "scenarioId": int(scenario_id),
        "query": str(query),
        "includeSeries": bool(include_series),
    })


def export_csv(scenario_id, path):
    """将指定方案的全部时程结果通道导出为 UTF-8 CSV 文件。"""
    return invoke("export_csv", {"scenarioId": int(scenario_id), "path": str(path)})


def export_mxmres(path, scenario_id=0):
    """导出多体结果归档（.mxmres）；scenario_id<=0 时导出全部已求解方案。"""
    return invoke("export_mxmres", {"path": str(path), "scenarioId": int(scenario_id)})


def export_loads(scenario_id, fmt, joint_id, node_id, path):
    """导出指定运动副的结构载荷卡片（fmt 支持 csv / mx / bdf / inp / cdb）。"""
    return invoke("export_loads", {
        "scenarioId": int(scenario_id),
        "format": str(fmt),
        "jointId": int(joint_id),
        "nodeId": int(node_id),
        "path": str(path),
    })


def export_report(scenario_id, path):
    """导出分析报告（.html 或 .pdf）。"""
    return invoke("export_report", {"scenarioId": int(scenario_id), "path": str(path)})


def run_dsl(script_text):
    """在 Python 中直接复用原有文本批处理命令流（set / clone_scenario / solve / export_loads / export_report）。"""
    return invoke("run_dsl", {"script": str(script_text)})


# ==================== 内部执行捕获（供脚本控制台与 --motion-run-py 使用） ====================

_EXEC_NAMESPACE = {}


def _exec_captured(b64_code, token, script_filename="<mxmotion_script>"):
    """在持久命名空间内执行用户 Python 代码，并将 stdout/stderr 与异常回传 C++。"""
    code_text = base64.b64decode(b64_code.encode("ascii")).decode("utf-8")
    buf = io.StringIO()
    ok = True
    err_text = ""

    ns = _EXEC_NAMESPACE
    ns["__name__"] = "__main__"
    ns["__file__"] = str(script_filename)
    ns["mxmotion"] = sys.modules[__name__]
    # 便捷别名：允许直接写 info() / solve() 等，也推荐显式写 mxmotion.xxx()
    ns.setdefault("json", json)

    with contextlib.redirect_stdout(buf), contextlib.redirect_stderr(buf):
        try:
            compiled = compile(code_text, str(script_filename), "exec")
            exec(compiled, ns, ns)
        except BaseException:
            ok = False
            err_text = traceback.format_exc()

    out_text = buf.getvalue()
    invoke("_py_capture_result", {
        "token": str(token),
        "ok": bool(ok),
        "stdout": out_text,
        "error": err_text,
    })
    return ok


# 注入 builtins 与 sys.modules 别名，确保底部命令行直接调用 mxmotion.xxx() 或 motion.xxx() 均可运行
sys.modules.setdefault("motion", sys.modules[__name__])
setattr(builtins, "mxmotion", sys.modules[__name__])
setattr(builtins, "motion", sys.modules[__name__])
