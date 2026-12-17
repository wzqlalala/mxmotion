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


# ==================== 基础信息、多模型管理与模型 I/O ====================

def _with_model(payload=None, model_id=None, model_name=None):
    out = dict(payload or {})
    if model_id is not None:
        out["modelId"] = int(model_id)
    if model_name is not None and str(model_name).strip():
        out["modelName"] = str(model_name).strip()
    return out


def list_models():
    """列出当前工作区已打开的全部多体模型（返回 activeModelId、modelCount 及各模型详情列表 models）。"""
    return invoke("list_models")


def switch_model(model_id_or_name=None, model_id=None, model_name=None):
    """按模型 ID（如 2）或模型名称（如 '多体动力学-2'）切换当前活动多体模型及三维视口上下文。"""
    payload = {}
    if isinstance(model_id_or_name, int):
        payload["modelId"] = int(model_id_or_name)
    elif isinstance(model_id_or_name, str) and model_id_or_name.strip():
        s = model_id_or_name.strip()
        if s.isdigit():
            payload["modelId"] = int(s)
        else:
            payload["modelName"] = s
    payload = _with_model(payload, model_id=model_id, model_name=model_name)
    return invoke("switch_model", payload)


def info(model_id=None, model_name=None):
    """查询指定或当前活动多体模型概览（模型 ID、各类实体数量、已求解方案及工作区全部模型列表 workspaceModels）。"""
    return invoke("info", _with_model(model_id=model_id, model_name=model_name))


def import_geometry(path, new_model=True):
    """导入 STEP / IGES / BREP 等三维 CAD 几何模型文件；new_model=True 时先新建空视口模型。"""
    return invoke("import_geometry", {"path": str(path), "newModel": bool(new_model)})


def import_json(path, new_model=False):
    """导入 .motion.json 运动数据文件；new_model=True 时先新建空视口模型。"""
    return invoke("import_json", {"path": str(path), "newModel": bool(new_model)})


def export_json(path, model_id=None, model_name=None):
    """将指定或当前活动多体模型导出为 .motion.json 文件。"""
    return invoke("export_json", _with_model({"path": str(path)}, model_id=model_id, model_name=model_name))


def refresh_ui():
    """刷新模型树与三维视口符号显示。"""
    return invoke("refresh_ui")


# ==================== 实体增删改查 ====================

def list_entities(collection, model_id=None, model_name=None):
    """列出指定集合（如 bodies / joints / springs / drives / contacts / vectorForces / sensors / scenarios）中的全部实体。"""
    return invoke("list_entities", _with_model({"collection": str(collection)}, model_id=model_id, model_name=model_name))


def get_entity(collection, entity_id, model_id=None, model_name=None):
    """获取指定集合中某 ID 实体的完整 JSON 字典。"""
    return invoke("get_entity", _with_model({"collection": str(collection), "id": int(entity_id)}, model_id=model_id, model_name=model_name))


def get_param(collection, entity_id, field, model_id=None, model_name=None):
    """读取指定实体的单个参数字段。"""
    return invoke("get_param", _with_model({
        "collection": str(collection),
        "id": int(entity_id),
        "field": str(field),
    }, model_id=model_id, model_name=model_name))


def set_param(collection, entity_id, field, value, model_id=None, model_name=None):
    """修改指定实体的参数字段（自动校验物理合法性并同步界面与模型树）。"""
    return invoke("set_param", _with_model({
        "collection": str(collection),
        "id": int(entity_id),
        "field": str(field),
        "value": value,
    }, model_id=model_id, model_name=model_name))


def add_entity(collection, data, model_id=None, model_name=None):
    """向指定集合新增实体（未提供 id/name 时自动分配），返回 {'id': int, 'entity': dict}。"""
    if not isinstance(data, dict):
        raise TypeError("data 必须为 dict")
    return invoke("add_entity", _with_model({"collection": str(collection), "data": data}, model_id=model_id, model_name=model_name))


def delete_entity(collection, entity_id, model_id=None, model_name=None):
    """删除指定集合中的实体并刷新模型树。"""
    return invoke("delete_entity", _with_model({"collection": str(collection), "id": int(entity_id)}, model_id=model_id, model_name=model_name))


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


def discover_assembly_joints(
    radial_tol_mm=1.5,
    coaxial_tol_mm=0.5,
    angle_tol_deg=2.0,
    face_gap_tol_mm=0.8,
    coaxial_mode="AutoShoulderOrLength",
    float_secondary_bearing=True,
    detect_single_planar=False,
    auto_create_bodies=True,
    **kwargs
):
    """根据三维 CAD 装配几何配合关系（同轴销孔、止推端面、同心球窝、多平面导槽）自动识别候选运动副列表。"""
    payload = {
        "radialClearanceTolMm": float(radial_tol_mm),
        "coaxialOffsetTolMm": float(coaxial_tol_mm),
        "angleTolDeg": float(angle_tol_deg),
        "faceGapTolMm": float(face_gap_tol_mm),
        "coaxialMode": str(coaxial_mode),
        "floatSecondaryCoaxialBearing": bool(float_secondary_bearing),
        "detectSinglePlaneAsPlanar": bool(detect_single_planar),
        "autoCreateBodiesIfMissing": bool(auto_create_bodies),
    }
    payload.update(kwargs)
    return invoke("discover_assembly_joints", payload)


def auto_create_joints(
    radial_tol_mm=1.5,
    coaxial_tol_mm=0.5,
    angle_tol_deg=2.0,
    face_gap_tol_mm=0.8,
    coaxial_mode="AutoShoulderOrLength",
    float_secondary_bearing=True,
    detect_single_planar=False,
    auto_create_bodies=True,
    prefill_friction_radius=True,
    enable_joint_friction=False,
    **kwargs
):
    """根据三维 CAD 装配几何配合关系一键识别并批量创建运动副，返回识别与新建摘要字典。"""
    payload = {
        "radialClearanceTolMm": float(radial_tol_mm),
        "coaxialOffsetTolMm": float(coaxial_tol_mm),
        "angleTolDeg": float(angle_tol_deg),
        "faceGapTolMm": float(face_gap_tol_mm),
        "coaxialMode": str(coaxial_mode),
        "floatSecondaryCoaxialBearing": bool(float_secondary_bearing),
        "detectSinglePlaneAsPlanar": bool(detect_single_planar),
        "autoCreateBodiesIfMissing": bool(auto_create_bodies),
        "prefillFrictionRadius": bool(prefill_friction_radius),
        "enableJointFriction": bool(enable_joint_friction),
    }
    payload.update(kwargs)
    return invoke("auto_create_joints", payload)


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


def add_tension_cable(name, body_i_id, body_j_id, local_i, local_j, stiffness=50.0, damping=0.5, preload_mode="FreeLength", **kwargs):
    data = {
        "name": str(name),
        "bodyIId": int(body_i_id),
        "bodyJId": int(body_j_id),
        "localI": [float(x) for x in local_i],
        "localJ": [float(x) for x in local_j],
        "stiffness": float(stiffness),
        "damping": float(damping),
        "preloadMode": str(preload_mode),
    }
    data.update(kwargs)
    return add_entity("tensionCables", data)


def add_flexible_cable(name, body_i_id, body_j_id, local_i, local_j, formulation="CorotationalBeam", route_mode="Straight", section_mode="Circular", **kwargs):
    data = {
        "name": str(name),
        "bodyIId": int(body_i_id),
        "bodyJId": int(body_j_id),
        "localI": [float(x) for x in local_i],
        "localJ": [float(x) for x in local_j],
        "formulation": str(formulation),
        "routeMode": str(route_mode),
        "sectionMode": str(section_mode),
    }
    data.update(kwargs)
    return add_entity("flexibleCables", data)


def add_pulley_cable(name, body_i_id, body_j_id, local_i, local_j, pulleys, stiffness=500.0, preload_mode="PreloadForce", tension_mode="EqualTension", **kwargs):
    data = {
        "name": str(name),
        "bodyIId": int(body_i_id),
        "bodyJId": int(body_j_id),
        "localI": [float(x) for x in local_i],
        "localJ": [float(x) for x in local_j],
        "pulleys": list(pulleys),
        "stiffness": float(stiffness),
        "preloadMode": str(preload_mode),
        "tensionMode": str(tension_mode),
    }
    data.update(kwargs)
    return add_entity("pulleyCables", data)


def add_drive(name, joint_id, drive_type="Velocity", expression="0", motion_type=None, **kwargs):
    if motion_type is None:
        try:
            j = get_entity("joints", int(joint_id))
            jt = str(j.get("jointType", j.get("type", "")))
            motion_type = "Translation" if jt in ("Translational", "移动副") else "Rotation"
        except Exception:
            motion_type = "Translation" if str(drive_type) == "Force" else "Rotation"
    data = {
        "name": str(name),
        "driveType": "JointDrive",
        "targetType": "Joint",
        "targetJointId": int(joint_id),
        "motionType": str(motion_type),
        "controlMode": str(drive_type),
        "expression": str(expression),
    }
    data.update(kwargs)
    return add_entity("drives", data)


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

def clone_scenario(base_id, analysis_type="Dynamic", name="派生工况", model_id=None, model_name=None):
    """基于已有求解方案克隆派生新工况，返回 {'id': newId, 'name': finalName}。"""
    return invoke("clone_scenario", _with_model({
        "baseId": int(base_id),
        "analysisType": str(analysis_type),
        "name": str(name),
    }, model_id=model_id, model_name=model_name))


def solve(scenario_id=None, model_id=None, model_name=None):
    """执行求解；scenario_id 为 None 或 <=0 时依次求解目标模型全部方案。"""
    sid = 0 if scenario_id is None else int(scenario_id)
    return invoke("solve", _with_model({"scenarioId": sid}, model_id=model_id, model_name=model_name))


def list_channels(scenario_id=1, model_id=None, model_name=None):
    """列出指定模型已求解方案的全部结果通道（支持跨模型传入 model_id 或 model_name）。"""
    return invoke("list_channels", _with_model({"scenarioId": int(scenario_id)}, model_id=model_id, model_name=model_name))


def get_channel(scenario_id, query, include_series=True, model_id=None, model_name=None):
    """按通道名/子串/sourceType:id:variable 读取结果曲线与统计指标（min/max/absPeak/mean/rms/peakToPeak/final）。"""
    return invoke("get_channel", _with_model({
        "scenarioId": int(scenario_id),
        "query": str(query),
        "includeSeries": bool(include_series),
    }, model_id=model_id, model_name=model_name))


def export_csv(scenario_id, path, model_id=None, model_name=None):
    """将指定方案的全部时程结果通道导出为 UTF-8 CSV 文件。"""
    return invoke("export_csv", _with_model({"scenarioId": int(scenario_id), "path": str(path)}, model_id=model_id, model_name=model_name))


def export_mxmres(path, scenario_id=0, model_id=None, model_name=None):
    """导出多体结果归档（.mxmres）；scenario_id<=0 时导出全部已求解方案。"""
    return invoke("export_mxmres", _with_model({"path": str(path), "scenarioId": int(scenario_id)}, model_id=model_id, model_name=model_name))


def export_loads(scenario_id, fmt, joint_id, node_id, path, model_id=None, model_name=None):
    """导出指定运动副的结构载荷卡片（fmt 支持 csv / mx / bdf / inp / cdb）。"""
    return invoke("export_loads", _with_model({
        "scenarioId": int(scenario_id),
        "format": str(fmt),
        "jointId": int(joint_id),
        "nodeId": int(node_id),
        "path": str(path),
    }, model_id=model_id, model_name=model_name))


def export_report(scenario_id_or_path, path=None, template="standard", **options):
    """导出多模板仿真分析报告（原生支持 .docx Word / .pdf / .html）。

    既支持 `export_report(1, 'out.docx', template='institute')`，
    也支持简写 `export_report('out.docx', template='institute')`（自动选用首个已求解方案）。
    """
    if path is None and isinstance(scenario_id_or_path, str):
        payload = {
            "path": str(scenario_id_or_path),
            "template": str(template),
        }
    else:
        payload = {
            "scenarioId": int(scenario_id_or_path),
            "path": str(path),
            "template": str(template),
        }
    payload.update(options)
    return invoke("export_report", payload)


# ==================== 专项分析：干涉间隙校核、状态空间线性化 Bode 频响与 DOE/参数寻优 ====================

def run_clearance(scenario_id=None, group_a=None, group_b=None, safety_threshold_mm=5.0,
                  frame_stride=1, exact_proximity=True, csv_path=None, include_samples=True):
    """执行全行程动态干涉与最小安全间隙检查（基于刚体位姿与柔体实时模态变形表面网格）。

    未显式传入 group_a / group_b 时自动沿用模型已保存分组或按活动构件 vs 固定构件智能分组。
    返回全局最小间隙 (mm)、最大穿透深度 (mm)、最大干涉体积 (mm^3)、最危险时刻及逐帧采样序列。
    """
    payload = {
        "safetyThresholdMm": float(safety_threshold_mm),
        "frameStride": int(frame_stride),
        "exactProximity": bool(exact_proximity),
        "includeSamples": bool(include_samples),
    }
    if scenario_id is not None:
        payload["scenarioId"] = int(scenario_id)
    if group_a is not None:
        payload["groupABodyIds"] = [int(x) for x in group_a]
    if group_b is not None:
        payload["groupBBodyIds"] = [int(x) for x in group_b]
    if csv_path:
        payload["csvPath"] = str(csv_path)
    return invoke("run_clearance", payload)


def discover_linearization_channels():
    """自动扫描当前模型可用的线性化激励输入端口 u 与传感器/响应输出端口 y。"""
    return invoke("discover_linearization_channels")


def linearize(scenario_id=None, operating_point="StaticEquilibrium", operating_time_sec=0.0,
              input_keys=None, output_keys=None, compute_frf=True,
              freq_min_hz=0.5, freq_max_hz=200.0, num_points=240, log_scale=True,
              excitation_amplitude=1.0, include_matrices=True, include_bode_series=True,
              state_space_csv=None, matlab_script=None, frf_csv=None, **extra):
    """执行平衡点约束零空间状态空间线性化、系统复模态特征值分解及 MIMO 频域强迫振动 Bode 频响提取。

    Args:
        operating_point: 'StaticEquilibrium'（静平衡工作点）、'SolvedFrame'（已求解瞬态帧）或 'InitialAssembled'。
        input_keys: 激励输入通道 key/名称列表（None 时自动选用默认激励通道）。
        output_keys: 响应输出通道 key/名称列表（None 时自动选用传感器或默认输出通道）。
        compute_frf: 是否同步扫频提取 Bode 幅频 (dB/线性) 与相频 (deg) 曲线及峰值共振/隔振起始频率指标。
    """
    payload = {
        "operatingPoint": str(operating_point),
        "operatingTimeSec": float(operating_time_sec),
        "computeFrf": bool(compute_frf),
        "freqMinHz": float(freq_min_hz),
        "freqMaxHz": float(freq_max_hz),
        "numPoints": int(num_points),
        "logScale": bool(log_scale),
        "excitationAmplitude": float(excitation_amplitude),
        "includeMatrices": bool(include_matrices),
        "includeBodeSeries": bool(include_bode_series),
    }
    if scenario_id is not None:
        payload["scenarioId"] = int(scenario_id)
    if input_keys is not None:
        payload["inputKeys"] = [str(k) for k in input_keys]
    if output_keys is not None:
        payload["outputKeys"] = [str(k) for k in output_keys]
    if state_space_csv:
        payload["stateSpaceCsvPath"] = str(state_space_csv)
    if matlab_script:
        payload["matlabScriptPath"] = str(matlab_script)
    if frf_csv:
        payload["frfCsvPath"] = str(frf_csv)
    payload.update(extra)
    return invoke("linearize", payload)


def discover_design_variables():
    """自动扫描当前模型可用的候选设计变量（铰点坐标、标记点、弹簧/衬套刚度、作动器安装点、控制器增益等）。"""
    return invoke("discover_design_variables")


def run_doe(variables=None, doe_method="LHS", sample_count=16, scenario_id=0, config=None, **extra):
    """直接启动试验设计（DOE，支持拉丁超立方 'LHS' 与正交表 'Orthogonal'）。"""
    payload = {
        "doeMethod": str(doe_method),
        "doeSampleCount": int(sample_count),
    }
    if scenario_id and int(scenario_id) > 0:
        payload["scenarioId"] = int(scenario_id)
    if variables is not None:
        payload["variables"] = list(variables)
    if config is not None:
        payload["config"] = dict(config)
    payload.update(extra)
    return invoke("run_doe", payload)


def run_sensitivity(variables=None, perturb_ratio=0.02, scenario_id=0, config=None, **extra):
    """执行中心差分归一化参数灵敏度分析（返回龙卷风图带符号贡献率排序）。"""
    payload = {
        "sensitivityPerturbRatio": float(perturb_ratio),
    }
    if scenario_id and int(scenario_id) > 0:
        payload["scenarioId"] = int(scenario_id)
    if variables is not None:
        payload["variables"] = list(variables)
    if config is not None:
        payload["config"] = dict(config)
    payload.update(extra)
    return invoke("run_sensitivity", payload)


def run_optimization(variables=None, algorithm="NelderMead", max_iterations=40,
                     warm_start_from_doe=True, apply_optimal=False, report_csv=None,
                     scenario_id=0, config=None, **extra):
    """直接启动多目标非线性约束设计优化器（支持 'NelderMead' 单纯形与 'Powell' 共轭方向法）。

    apply_optimal=True 时自动将寻优得到的最优参数写回当前活动模型并创建可撤销快照。
    """
    payload = {
        "algorithm": str(algorithm),
        "maxIterations": int(max_iterations),
        "warmStartFromDoe": bool(warm_start_from_doe),
        "applyOptimal": bool(apply_optimal),
    }
    if scenario_id and int(scenario_id) > 0:
        payload["scenarioId"] = int(scenario_id)
    if variables is not None:
        payload["variables"] = list(variables)
    if config is not None:
        payload["config"] = dict(config)
    if report_csv:
        payload["reportCsvPath"] = str(report_csv)
    payload.update(extra)
    return invoke("run_optimization", payload)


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
