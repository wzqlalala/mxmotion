#!/usr/bin/env python3
"""MxSim.Motion 运动数据 JSON 离线校验脚本（零第三方依赖，若安装 jsonschema 会同步执行 Schema 校验）。

用法：
    python validate_motion_json.py model.motion.json [more.motion.json ...]
    python validate_motion_json.py --all-in-dir .
"""

from __future__ import annotations

import json
import math
import sys
from pathlib import Path
from typing import Any

FORCE_SHARED_COLLECTIONS = (
    "vectorForces",
    "scalarForces",
    "scalarTorques",
    "threePointForces",
    "threePointTorques",
)

JOINT_TYPES = {
    "Revolute", "Translational", "Cylindrical", "Spherical", "Fixed",
    "Universal", "Hooke", "Screw", "Planar",
    "PointLine", "PointPlane", "Line", "Parallel", "Perpendicular", "Direction",
    "Centripetal", "ConstantVelocity", "Coupling", "Gear",
    "PointOnCurve", "PointOnSurface", "CurveOnCurve",
}

COUPLING_TYPES = {"Gear", "GearRack", "Cable"}
DRIVE_MODES = {"Position", "Velocity", "Acceleration", "Force", "Torque"}
BODY_DRIVE_MODES = {"LinearPosition", "LinearSpeed", "RotationAngle", "RotationSpeed", "Pose"}
SPRING_TYPES = {"Translational", "Torsional", "BodyPoint"}
SENSOR_TYPES = {
    "BodyDisplacement", "BodyVelocity", "BodyAcceleration",
    "JointReaction", "DriveActuation", "Distance", "Angle", "Output", "Expression",
}
HYDRAULIC_NODE_TYPES = {"Tank", "PressureSource", "Chamber"}
HYDRAULIC_COMPONENT_TYPES = {
    "Pump", "FlowSource", "DirectionalValve", "ServoValve",
    "ReliefValve", "PressureReducingValve", "SequenceValve",
    "CheckValve", "ThrottleValve", "Pipe", "Filter", "Accumulator", "PortConnection",
}
SUPPLY_MODES = {"DirectionalValve", "FlowCommand", "ClosedPort", "ExternalCircuit"}
ANALYSIS_TYPES = {"Dynamic", "Kinematic", "Static", "PreloadedDynamics", "QuasiStatic"}
PRESET_MODES = {"AUTO", "FAST", "CONTACT", "ROBUST", "HIGH_PRECISION"}


def is_num(v: Any) -> bool:
    return type(v) in (int, float) and -sys.float_info.max <= v <= sys.float_info.max


def is_vec3(v: Any) -> bool:
    return isinstance(v, dict) and all(k in v and is_num(v[k]) for k in ("x", "y", "z"))


def check_curve_1d(obj: Any, path: str, errors: list[str]) -> None:
    if not isinstance(obj, dict):
        errors.append(f"{path}: 须为对象")
        return
    mode = obj.get("mode", "None")
    if mode not in ("None", "Table", "Expression"):
        errors.append(f"{path}.mode: 非法枚举值 {mode!r}")
        return
    if mode == "Table":
        xs = obj.get("xs", [])
        ys = obj.get("ys", [])
        if not isinstance(xs, list) or not isinstance(ys, list) or len(xs) < 2 or len(xs) != len(ys):
            errors.append(f"{path}: Table 模式要求 xs 与 ys 等长且不少于 2 个采样点")
            return
        for i, (x, y) in enumerate(zip(xs, ys)):
            if not is_num(x) or not is_num(y):
                errors.append(f"{path}: 第 {i} 个采样点非有限数值")
                return
            if i > 0 and x <= xs[i - 1]:
                errors.append(f"{path}.xs: 第 {i} 点 ({x}) 须严格大于前一点 ({xs[i - 1]})")
                return


def check_harness(lines: list, bodies: list, errors: list[str]) -> None:
    """检查稳定编号和拓扑。重采样、夹具位置及共点误差由安装求解复核。"""
    keys = ("harnessBranch", "harnessGuides", "cableContacts")
    if not any(any(key in line for key in keys) for line in lines):
        return

    def integer(value, low=0, high=2147483647):
        return type(value) is int and low <= value <= high

    def elements(line):
        n = line.get("elementCount", 10)
        return n if integer(n, 2, 64) else 0

    def beam(line):
        return line.get("formulation", "CorotationalBeam") == "CorotationalBeam"

    def round_section(line):
        kind = line.get("sectionMode", "Circular")
        diameter = line.get("inspectionDiameter" if kind == "DirectRigidity" else "outerDiameter")
        return kind in ("Circular", "DirectRigidity") and is_num(diameter) and diameter > 0

    def entries(line, key, path):
        rows = line.get(key, [])
        if not isinstance(rows, list):
            errors.append(f"{path}.{key} 应为数组")
            return
        for i, row in enumerate(rows):
            label = f"{path}.{key}[{i}]"
            if not isinstance(row, dict):
                errors.append(f"{label} 应为对象")
            else:
                yield row, label

    supports = {-1}
    supports.update(b["id"] for b in bodies if integer(b.get("id")) and b.get("enabled", True) is True)
    indexed, guides, parents, pairs = {}, {}, {}, {}
    for i, line in enumerate(lines):
        if not integer(line.get("id")):
            errors.append(f"flexibleCables[{i}].id 请指定有效编号")
            continue
        ident = line["id"]
        indexed[ident] = line
        used = guides[ident] = set()
        path = f"flexibleCables[{ident}]"
        n = elements(line)
        if not n:
            errors.append(f"{path}.elementCount 须为 2 至 64 的整数")
        if not isinstance(line.get("enabled", True), bool):
            errors.append(f"{path}.enabled 应为布尔值")
        if not any(key in line for key in keys):
            continue
        if line.get("enabled", True) and line.get("dynamicStart") == "Equilibrium":
            errors.append(f"{path}.dynamicStart 参与线束关系时请选择 Installed")
        if ("harnessBranch" in line or "harnessGuides" in line) and not beam(line):
            errors.append(f"{path}.formulation 分支与导向须使用共旋梁")
        for g, label in entries(line, "harnessGuides", path):
            mode, node = g.get("mode"), g.get("node")
            if mode not in ("Slide", "Pivot", "Clamp"):
                errors.append(f"{label}.mode 请选择 Slide、Pivot 或 Clamp")
            if mode == "Slide" or "axis" in g:
                axis = g.get("axis")
                if not is_vec3(axis) or not 1.e-10 < math.sqrt(sum(float(axis[k]) * axis[k] for k in "xyz")) < math.inf:
                    errors.append(f"{label}.axis 应为有限方向向量，模长须大于 1e-10")
            if not integer(g.get("bodyId"), -1) or g["bodyId"] not in supports:
                errors.append(f"{label}.bodyId 请选择已启用的支承体或地面 -1")
            if not integer(g.get("elementCount"), 2, 64) or g["elementCount"] != n:
                errors.append(f"{label}.elementCount 与当前离散不符，请重选节点")
            if not integer(node, 0, n) or node in used or (
                node in (0, n) and line.get("endConditionI" if node == 0 else "endConditionJ") != "Free"
            ):
                errors.append(f"{label}.node 请选择有效且未夹持的节点")
            else:
                used.add(node)

    for ident, line in indexed.items():
        path = f"flexibleCables[{ident}]"
        active = line.get("enabled", True)

        def target(ref, label):
            other = indexed.get(ref) if integer(ref) else None
            if other is None or (active and not other.get("enabled", True)):
                errors.append(f"{label} 引用线缆不存在或未启用")
                return None
            if active and other.get("dynamicStart") == "Equilibrium":
                errors.append(f"{label} 所引用的线缆须采用 Installed 初态")
            return other

        if "harnessBranch" in line:
            label = path + ".harnessBranch"
            branch = line["harnessBranch"]
            if not isinstance(branch, dict):
                errors.append(f"{label} 应为对象")
            else:
                end, ref, k = branch.get("end"), branch.get("mainId"), branch.get("mainNode")
                if end not in ("I", "J") or branch.get("mode") not in ("Pivot", "Weld"):
                    errors.append(f"{label} 请选择端 I 或 J 以及 Pivot 或 Weld")
                elif (line.get("endCondition" + end) != "Free" or not is_vec3(line.get("local" + end))
                      or (0 if end == "I" else elements(line)) in guides[ident]):
                    errors.append(f"{label}.end 请使用有坐标且未夹持的自由端")
                main = target(ref, label + ".mainId")
                if main is not None:
                    n = elements(main)
                    if ref == ident or not beam(main):
                        errors.append(f"{label}.mainId 请选择另一条共旋梁")
                    if not integer(branch.get("mainElements"), 2, 64) or branch["mainElements"] != n:
                        errors.append(f"{label}.mainElements 已失效，请重新选择主线内点")
                    if not integer(k, 1, n - 1) or k in guides[ref]:
                        errors.append(f"{label}.mainNode 请选择主线未夹持的内部节点")
                    else:
                        parents[ident] = (ref, k)

        for c, label in entries(line, "cableContacts", path):
            if not isinstance(c.get("enabled", True), bool):
                errors.append(f"{label}.enabled 应为布尔值")
            ref = c.get("otherId")
            friction = c.get("friction", 0)
            sliding = is_num(friction) and friction > 0
            for key in ("stiffness", "damping", "ramp", "friction", "transitionSpeed"):
                if key == "transitionSpeed" and key not in c and not sliding:
                    continue
                value = friction if key == "friction" else c.get(key)
                positive = key not in ("friction", "damping")
                if not is_num(value) or value < 0 or (positive and value == 0):
                    errors.append(f"{label}.{key} 请输入有限{'正数' if positive else '非负数'}")
            other = target(ref, label + ".otherId")
            if other is None:
                continue
            pair = tuple(sorted((ident, ref)))
            if pair in pairs:
                errors.append(f"{label} 与 {pairs[pair]} 重复，每对仅声明一次")
            pairs[pair] = label
            if ident == ref and elements(line) < 3:
                errors.append(f"{label} 自接触至少需要三个单元")
            if not round_section(line) or not round_section(other):
                errors.append(f"{label} 请指定圆截面外径或直接刚度的检查外径")
            if sliding and not (beam(line) and beam(other)):
                errors.append(f"{label}.friction 滑动摩擦仅适用于共旋梁")

    done = set()
    for ident in parents:
        seen = set()
        while ident in parents and ident not in done:
            if ident in seen:
                errors.append(f"flexibleCables[{ident}].harnessBranch 请解除循环连接")
                break
            seen.add(ident)
            ident = parents[ident][0]
        done.update(seen)
    for (a, b), label in pairs.items():
        if a != b and ((a in parents and parents[a][0] == b) or (b in parents and parents[b][0] == a)
                       or (a in parents and parents[a] == parents.get(b))):
            errors.append(f"{label} 两线共享分支点，请移除这对接触")


def validate_file(json_path: Path, schema: dict[str, Any] | None) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warnings: list[str] = []

    try:
        data = json.loads(json_path.read_text(encoding="utf-8-sig"))
    except Exception as exc:
        return [f"JSON 语法解析失败: {exc}"], warnings

    if not isinstance(data, dict):
        return ["根节点必须为 JSON 对象"], warnings

    # 1. 可选 jsonschema 校验
    if schema is not None:
        try:
            import jsonschema  # type: ignore

            validator = jsonschema.Draft7Validator(schema)
            for err in sorted(validator.iter_errors(data), key=lambda e: list(e.path)):
                loc = ".".join(str(p) for p in err.path) or "<root>"
                errors.append(f"[Schema] {loc}: {err.message}")
        except ImportError:
            pass

    # 2. 根节点与版本
    fv = data.get("formatVersion", 1)
    if fv != 1:
        errors.append(f"formatVersion 必须为 1（当前为 {fv!r}）")
    md = data.get("motionData")
    if not isinstance(md, dict):
        errors.append("缺少必填对象 motionData")
        return errors, warnings

    # 3. 收集各集合 ID 并校验唯一性
    id_sets: dict[str, set[int]] = {}
    force_shared_ids: dict[int, str] = {}

    for col_name, items in md.items():
        if not isinstance(items, list):
            continue
        seen: set[int] = set()
        for idx, item in enumerate(items):
            if not isinstance(item, dict) or "id" not in item:
                continue
            eid = item["id"]
            if not isinstance(eid, int) or isinstance(eid, bool) or eid < 0:
                errors.append(f"motionData.{col_name}[{idx}].id 必须为非负整数（当前 {eid!r}）")
                continue
            if eid in seen:
                errors.append(f"motionData.{col_name} 存在重复 id={eid}")
            seen.add(eid)
            if col_name in FORCE_SHARED_COLLECTIONS:
                if eid in force_shared_ids:
                    errors.append(
                        f"力元共享 ID 冲突：id={eid} 同时出现在 {force_shared_ids[eid]} 与 {col_name}"
                    )
                else:
                    force_shared_ids[eid] = col_name
        id_sets[col_name] = seen

    def check_ref(col: str, ref_id: Any, owner: str, allow_ground: bool = False) -> None:
        if ref_id is None:
            return
        if not isinstance(ref_id, int) or isinstance(ref_id, bool):
            errors.append(f"{owner}: 引用 ID 须为整数（当前 {ref_id!r}）")
            return
        if allow_ground and ref_id == -1:
            return
        if ref_id not in id_sets.get(col, set()):
            errors.append(f"{owner}: 引用的 {col} id={ref_id} 不存在")

    # 4. 逐集合语义与物理量程检查
    for b in md.get("bodies", []):
        where = f"bodies[{b.get('id')}]"
        if "centerOfMass" in b and not is_vec3(b["centerOfMass"]):
            errors.append(f"{where}.centerOfMass 须为 {{x,y,z}} 向量对象")
        if "inertia" in b:
            iner = b["inertia"]
            if not isinstance(iner, list) or len(iner) != 6 or not all(is_num(x) for x in iner):
                errors.append(f"{where}.inertia 须为 6 元有限数值数组 [Ixx,Iyy,Izz,Ixy,Ixz,Iyz]")
        if "geoEntityNames" in b and "geoEntityIds" in b:
            ids = b["geoEntityIds"]
            names = b["geoEntityNames"]
            if isinstance(ids, list) and len(ids) > 0 and isinstance(names, list) and len(names) != len(ids):
                errors.append(f"{where}: 非空 geoEntityIds 与 geoEntityNames 长度不一致")

    for j in md.get("joints", []):
        where = f"joints[{j.get('id')}]"
        jt = j.get("jointType")
        if jt not in JOINT_TYPES:
            errors.append(f"{where}.jointType 非法或不受求解器支持: {jt!r}")
        check_ref("bodies", j.get("actionBodyId"), f"{where}.actionBodyId", allow_ground=True)
        check_ref("bodies", j.get("baseBodyId"), f"{where}.baseBodyId", allow_ground=True)
        if not is_vec3(j.get("origin")):
            errors.append(f"{where}.origin 须为 {{x,y,z}} 对象")

    for c in md.get("couplings", []):
        where = f"couplings[{c.get('id')}]"
        if c.get("couplingType") not in COUPLING_TYPES:
            errors.append(f"{where}.couplingType 非法: {c.get('couplingType')!r}")
        check_ref("joints", c.get("firstJointId"), f"{where}.firstJointId")
        check_ref("joints", c.get("secondJointId"), f"{where}.secondJointId")

    for d in md.get("drives", []):
        where = f"drives[{d.get('id')}]"
        if d.get("controlMode") not in DRIVE_MODES:
            errors.append(f"{where}.controlMode 不受支持: {d.get('controlMode')!r}")
        check_ref("joints", d.get("targetJointId"), f"{where}.targetJointId")
        tx, ty = d.get("driveTableX", []), d.get("driveTableY", [])
        if (tx or ty) and (len(tx) != len(ty) or len(tx) < 2):
            errors.append(f"{where}: driveTableX 与 driveTableY 须等长且不少于 2 点")

    for bd in md.get("bodyDrives", []):
        where = f"bodyDrives[{bd.get('id')}]"
        if bd.get("bodyDriveMode") not in BODY_DRIVE_MODES:
            errors.append(f"{where}.bodyDriveMode 非法: {bd.get('bodyDriveMode')!r}")
        check_ref("bodies", bd.get("targetBodyId"), f"{where}.targetBodyId")
        check_ref("bodies", bd.get("referenceBodyId", -1), f"{where}.referenceBodyId", allow_ground=True)

    for m in md.get("markers", []):
        where = f"markers[{m.get('id')}]"
        check_ref("bodies", m.get("bodyId"), f"{where}.bodyId", allow_ground=True)

    for sp in md.get("springs", []):
        where = f"springs[{sp.get('id')}]"
        st = sp.get("springType")
        if st not in SPRING_TYPES:
            errors.append(f"{where}.springType 非法: {st!r}")
        elif st in ("Translational", "Torsional"):
            check_ref("joints", sp.get("jointId"), f"{where}.jointId")
        else:
            check_ref("bodies", sp.get("bodyIId"), f"{where}.bodyIId", allow_ground=True)
            check_ref("bodies", sp.get("bodyJId"), f"{where}.bodyJId", allow_ground=True)
        vc = sp.get("velocityCurve")
        if isinstance(vc, dict) and vc.get("enabled"):
            if "stiffnessCurve" in vc:
                check_curve_1d(vc["stiffnessCurve"], f"{where}.velocityCurve.stiffnessCurve", errors)
            if "dampingCurve" in vc:
                check_curve_1d(vc["dampingCurve"], f"{where}.velocityCurve.dampingCurve", errors)

    for f in md.get("vectorForces", []):
        where = f"vectorForces[{f.get('id')}]"
        if "actionPointMode" in f:
            ref = f["actionPointMode"]
            if ref not in ("BodyFixed", "GlobalFixed"):
                errors.append(f"{where}.actionPointMode 应为 BodyFixed 或 GlobalFixed")
            if ref == "BodyFixed" and not is_vec3(f.get("actionPoint")):
                errors.append(f"{where} 随体作用点缺少初始坐标 actionPoint")
            pressure = any(key in f for key in (
                "pressureFace", "pressureAreaMm2", "pressureMPa", "pressureExpression", "pressureReverse"))
            law = any(isinstance(f.get(k), dict) and f[k].get("enabled") is True
                      for k in ("velocityCurve", "velocityCurveLaw"))
            if pressure or law or f.get("loadType") != "Force":
                errors.append(f"{where}.actionPointMode 仅适用于普通矢量力")
        if f.get("loadType") == "Aerodynamic":
            check_ref("bodies", f.get("bodyId"), f"{where}.bodyId")
            cfg = f.get("aerodynamics")
            if not isinstance(cfg, dict):
                errors.append(f"{where} 缺少气动力参数 aerodynamics")
                continue
            if not is_vec3(f.get("actionPoint")) or not is_vec3(cfg.get("windMS")):
                errors.append(f"{where} 需要三维作用点 actionPoint 和来流速度 windMS")
            if not is_vec3(f.get("direction")) or math.hypot(*(f["direction"][k] for k in "xyz")) < 1.e-12:
                errors.append(f"{where} 升力参考法向 direction 须为非零三维矢量")
            for key in ("referenceAreaM2", "densityKgM3"):
                if not is_num(cfg.get(key)) or cfg[key] <= 0:
                    errors.append(f"{where}.{key} 须为有限正数")
            if not isinstance(cfg.get("windScale","1"), str) or not cfg.get("windScale","1").strip():
                errors.append(f"{where}.windScale 须为非空倍率表达式")
            if "pressureFace" in f:
                area = f.get("pressureAreaMm2")
                ref = cfg.get("referenceAreaM2")
                if not f["pressureFace"] or not is_num(area) or not is_num(ref) or not math.isclose(area*1.e-6, ref, rel_tol=1.e-9):
                    errors.append(f"{where} 受力面面积与参考面积不符")
            rows = cfg.get("polar", [])
            if not isinstance(rows, list) or len(rows)==1:
                errors.append(f"{where}.polar 应为空表或至少两组攻角系数")
            elif rows:
                last = -math.inf
                for n, entry in enumerate(rows):
                    if (not isinstance(entry, list) or len(entry)!=3 or not all(is_num(v) for v in entry) or
                            not -90<=entry[0]<=90 or entry[0]<=last or entry[2]<0):
                        errors.append(f"{where}.polar[{n}] 需要递增攻角（−90 至 90 度）、升力系数和非负阻力系数")
                        break
                    last = entry[0]
            elif not is_num(cfg.get("cl")) or not is_num(cfg.get("cd")) or cfg["cd"]<0:
                errors.append(f"{where} 无系数表时须提供 cl 和非负的 cd")
        elif any(k in f for k in ("pressureFace", "pressureMPa", "pressureExpression", "pressureAreaMm2", "pressureReverse")):
            check_ref("bodies", f.get("bodyId"), f"{where}.bodyId")
            if f.get("loadType") != "Force" or not f.get("pressureFace"):
                errors.append(f"{where} 需要矢量力类型和有效的受压面标识")
            if any(k in f for k in ("velocityCurve", "velocityCurveLaw")) or f.get("cadReferences"):
                errors.append(f"{where} 平面压力不能同时使用曲线本构或独立作用点")
            if f.get("magnitudeMode") == "Expression":
                if not str(f.get("pressureExpression", "")).strip():
                    errors.append(f"{where} 缺少压力函数")
            elif "pressureMPa" not in f:
                errors.append(f"{where} 缺少常量压力")

    for fcol in ("scalarForces", "scalarTorques"):
        for f in md.get(fcol, []):
            where = f"{fcol}[{f.get('id')}]"
            check_ref("bodies", f.get("bodyIId"), f"{where}.bodyIId", allow_ground=True)
            check_ref("bodies", f.get("bodyJId"), f"{where}.bodyJId", allow_ground=True)
            vc = f.get("velocityCurve")
            if isinstance(vc, dict) and vc.get("enabled"):
                if "loadVsRelVelCurve" in vc:
                    check_curve_1d(vc["loadVsRelVelCurve"], f"{where}.velocityCurve.loadVsRelVelCurve", errors)
                if "loadVsGapCurve" in vc:
                    check_curve_1d(vc["loadVsGapCurve"], f"{where}.velocityCurve.loadVsGapCurve", errors)

    flex_targets = set()
    for source in ("autoFlexBodies", "importedMnfBodies"):
        for body in md.get(source, []):
            target = body.get("targetBodyId")
            if body.get("enabled", True) and type(target) is int:
                if target in flex_targets:
                    errors.append(f"运动体 {target} 重复启用了柔性定义")
                flex_targets.add(target)

    for ct in md.get("contacts", []):
        where = f"contacts[{ct.get('id')}]"
        check_ref("bodies", ct.get("actionBodyId"), f"{where}.actionBodyId")
        check_ref("bodies", ct.get("baseBodyId"), f"{where}.baseBodyId")
        if ct.get("actionBodyId") == ct.get("baseBodyId"):
            errors.append(f"{where}: actionBodyId 与 baseBodyId 不能为同一运动体")
        if ct.get("flexSampling", "Balanced") not in ("Balanced", "Action", "Base"):
            errors.append(f"{where}.flexSampling 请选择 Balanced、Action 或 Base")
        cc = ct.get("contactCurve", ct.get("contactCurveLaw"))
        if ct.get("enabled", True) and any(ct.get(k) in flex_targets for k in ("actionBodyId", "baseBodyId")):
            if "analyticContact" in ct or ct.get("geometryMode", "Auto") not in ("Auto", "ExactMesh"):
                errors.append(f"{where} 柔性接触请使用实际外表面，选择 Auto 或 ExactMesh")
            if isinstance(cc, dict) and cc.get("enabled") and any(
                cc.get(k) != "BaseConstant" for k in ("stiffnessMode", "dampingMode")
            ):
                errors.append(f"{where} 柔性接触请使用常数参数，关闭接触曲线")
            positive = ["stiffness", "forceExponent", "penetrationDepth"]
            if ct.get("frictionEnabled"):
                positive.extend(("stictionVelocity", "frictionVelocity"))
            for key in positive:
                if key in ct and (not is_num(ct[key]) or ct[key] <= 0):
                    errors.append(f"{where}.{key} 需要正数")
            for key in ("materialDamping", "staticFriction", "dynamicFriction"):
                if key in ct and (not is_num(ct[key]) or ct[key] < 0):
                    errors.append(f"{where}.{key} 需要非负数")
        if isinstance(cc, dict) and cc.get("enabled"):
            if "stiffnessCurve" in cc:
                check_curve_1d(cc["stiffnessCurve"], f"{where}.contactCurve.stiffnessCurve", errors)
            if "dampingCurve" in cc:
                check_curve_1d(cc["dampingCurve"], f"{where}.contactCurve.dampingCurve", errors)

    for af in md.get("autoFlexBodies", []):
        where = f"autoFlexBodies[{af.get('id')}]"
        check_ref("bodies", af.get("targetBodyId"), f"{where}.targetBodyId")

    for mnf in md.get("importedMnfBodies", []):
        where = f"importedMnfBodies[{mnf.get('id')}]"
        check_ref("bodies", mnf.get("targetBodyId"), f"{where}.targetBodyId")
        for jid_str in (mnf.get("jointBindings") or {}).keys():
            try:
                check_ref("joints", int(jid_str), f"{where}.jointBindings[{jid_str}]")
            except ValueError:
                errors.append(f"{where}.jointBindings 键须为运动副 ID 字符串: {jid_str!r}")

    for tc in md.get("tensionCables", []):
        where = f"tensionCables[{tc.get('id')}]"
        if "markerIId" in tc or "markerJId" in tc:
            check_ref("markers", tc.get("markerIId"), f"{where}.markerIId")
            check_ref("markers", tc.get("markerJId"), f"{where}.markerJId")
        else:
            check_ref("bodies", tc.get("bodyIId"), f"{where}.bodyIId", allow_ground=True)
            check_ref("bodies", tc.get("bodyJId"), f"{where}.bodyJId", allow_ground=True)
        if tc.get("preloadMode", "FreeLength") not in ("FreeLength", "PreloadForce"):
            errors.append(f"{where}.preloadMode 非法: {tc.get('preloadMode')!r}")
        if not is_num(tc.get("stiffness")) or tc["stiffness"] <= 0:
            errors.append(f"{where}.stiffness 必须为正数")

    plugins = data.get("pluginExtensions", {})
    vehicle = plugins.get("vehicle", {}) if isinstance(plugins, dict) else {}
    if isinstance(vehicle, dict) and isinstance(vehicle.get("entities"), list):
        id_sets["tires"] = {t["id"] for t in vehicle["entities"] if isinstance(t, dict) and
                            t.get("kind") == 1 and type(t.get("id")) is int}
    for s in md.get("sensors", []):
        where = f"sensors[{s.get('id')}]"
        st = s.get("sensorType")
        if st not in SENSOR_TYPES:
            errors.append(f"{where}.sensorType 非法: {st!r}")
        if st in ("BodyDisplacement", "BodyVelocity", "BodyAcceleration"):
            check_ref("bodies", s.get("targetBodyId"), f"{where}.targetBodyId")
        elif st == "JointReaction":
            check_ref("joints", s.get("targetJointId"), f"{where}.targetJointId")
        elif st == "DriveActuation":
            check_ref("drives", s.get("targetDriveId"), f"{where}.targetDriveId")

        elif st == "Expression":
            for key in ("expression", "outputUnit"):
                if not isinstance(s.get(key), str) or not s[key].strip():
                    errors.append(f"{where}.{key} 不能为空")
        elif st == "Output":
            src = s.get("sourceType")
            if not isinstance(src, str) or not src or not s.get("variable") or s.get("sourceId") is None:
                errors.append(f"{where} 须填写 sourceType、sourceId 与 variable")
            elif src in id_sets or src == "tires":
                check_ref(src, s.get("sourceId", -1), f"{where}.sourceId")
            else:
                warnings.append(f"{where}: 请在软件内核对扩展输出 {src} 及变量")
        elif st == "Angle":
            for key in ("bodyAId", "bodyBId", "axisBodyId"):
                check_ref("bodies", s.get(key, -1), f"{where}.{key}", allow_ground=True)
            directions = ("axisDirection", "axisDirectionB") if s.get("variable") == "SwingAngle" else ("axisDirection",)
            for key in directions:
                v = s.get(key)
                if not is_vec3(v) or not any(v[c] for c in "xyz"):
                    errors.append(f"{where}.{key} 应为非零方向")
        elif st == "Distance":
            for key in ("pointA", "pointB"):
                point = s.get(key, {})
                if isinstance(point, dict):
                    check_ref("bodies", point.get("bodyId", -1), f"{where}.{key}.bodyId", allow_ground=True)

    for ref in md.get("controlInputs", []):
        if ref.get("inputType") == "CustomCurve":
            where = f"controlInputs[{ref.get('id')}]"
            data = ref.get("curvePoints")
            if not isinstance(data, list) or len(data) < 2:
                errors.append(f"{where}.curvePoints 至少需要两组时间和目标值")
            else:
                last = -math.inf
                for index, pair in enumerate(data, 1):
                    if not isinstance(pair, list) or len(pair) != 2 or not all(is_num(v) for v in pair) or pair[0] <= last:
                        errors.append(f"{where}.curvePoints 第 {index} 行应包含递增时间和有限的目标值")
                        break
                    last = pair[0]
        if ref.get("inputType") != "Expression":
            continue
        for key in ("expression", "outputUnit"):
            if not isinstance(ref.get(key), str) or not ref.get(key).strip():
                errors.append(f"controlInputs[{ref.get('id')}].{key} 需要非空文本")

    for ctrl in md.get("controllers", []):
        where = f"controllers[{ctrl.get('id')}]"
        check_ref("drives", ctrl.get("targetDriveId"), f"{where}.targetDriveId")
        if ctrl.get("targetInputId", -1) != -1:
            check_ref("controlInputs", ctrl.get("targetInputId"), f"{where}.targetInputId")
        if ctrl.get("feedbackSource") == "Sensor":
            check_ref("sensors", ctrl.get("feedbackSensorId"), f"{where}.feedbackSensorId")

    for hn in md.get("hydraulicNodes", []):
        where = f"hydraulicNodes[{hn.get('id')}]"
        if hn.get("nodeType") not in HYDRAULIC_NODE_TYPES:
            errors.append(f"{where}.nodeType 非法: {hn.get('nodeType')!r}")

    for hc in md.get("hydraulicComponents", []):
        where = f"hydraulicComponents[{hc.get('id')}]"
        if hc.get("componentType") not in HYDRAULIC_COMPONENT_TYPES:
            errors.append(f"{where}.componentType 非法: {hc.get('componentType')!r}")
        for key in (
            "suctionNodeId", "deliveryNodeId", "portPNodeId", "portTNodeId",
            "portANodeId", "portBNodeId", "inletNodeId", "outletNodeId", "targetNodeId",
        ):
            if key in hc:
                check_ref("hydraulicNodes", hc[key], f"{where}.{key}", allow_ground=True)

    for cyl in md.get("hydraulicCylinders", []):
        where = f"hydraulicCylinders[{cyl.get('id')}]"
        if cyl.get("supplyMode") not in SUPPLY_MODES:
            errors.append(f"{where}.supplyMode 非法: {cyl.get('supplyMode')!r}")
        if is_num(cyl.get("pistonDiameter")) and is_num(cyl.get("rodDiameter")):
            if cyl["rodDiameter"] >= cyl["pistonDiameter"]:
                errors.append(f"{where}: rodDiameter 必须严格小于 pistonDiameter")
        if cyl.get("mountMode") == "Joint":
            check_ref("joints", cyl.get("targetJointId"), f"{where}.targetJointId")
        if cyl.get("supplyMode") == "ExternalCircuit":
            check_ref("hydraulicNodes", cyl.get("portANodeId", -1), f"{where}.portANodeId")
            check_ref("hydraulicNodes", cyl.get("portBNodeId", -1), f"{where}.portBNodeId")

    for inv in md.get("inverters", []):
        where = f"inverters[{inv.get('id')}]"
        if inv.get("supplyId", -1) != -1:
            check_ref("powerSupplies", inv.get("supplyId"), f"{where}.supplyId")

    cables = md.get("flexibleCables", [])
    if not isinstance(cables, list) or not all(isinstance(line, dict) for line in cables):
        errors.append("flexibleCables 应为对象数组")
        cables = []
    check_harness(cables, md.get("bodies", []), errors)
    for fc in cables:
        where = f"flexibleCables[{fc.get('id')}]"
        method = fc.get("contactMethod", "Node")
        if method not in ("Node", "Distributed"):
            errors.append(f"{where}.contactMethod 应为 Node 或 Distributed")
        if "contactEnabled" in fc and not isinstance(fc["contactEnabled"], bool):
            errors.append(f"{where}.contactEnabled 应为布尔值")
        for key in ("contactMaxSpacing", "contactLineStiffness", "contactLineDamping"):
            if key not in fc and not (fc.get("contactEnabled") and method == "Distributed"):
                continue
            v = fc.get(key)
            if not is_num(v) or v < 0 or (key != "contactLineDamping" and v == 0):
                errors.append(f"{where}.{key} 需要有效数值，间距和单位长度刚度须为正，单位长度阻尼不得为负")
        start = fc.get("dynamicStart", "Installed")
        if start not in ("Installed", "Equilibrium"):
            errors.append(f"{where}.dynamicStart 应为 Installed 或 Equilibrium")
        elif start == "Equilibrium":
            if fc.get("formulation", "CorotationalBeam") != "CorotationalBeam":
                errors.append(f"{where}.dynamicStart 自重平衡只支持共旋梁")
            if fc.get("contactEnabled", False) is not False:
                errors.append(f"{where}.dynamicStart 自重平衡要求关闭线缆接触")
            middle = fc.get("waypoints")
            fixed = fc.get("routeMode") == "Waypoints" and isinstance(middle, list) and any(
                isinstance(w, dict) and w.get("clampMode") == "Clamped" for w in middle)
            if not fixed and all(fc.get(k, "Clamped") != "Clamped" for k in ("endConditionI", "endConditionJ")):
                errors.append(f"{where}.dynamicStart 自重平衡需要至少一处固夹")
        for key in ("archOffsetI", "archOffsetMid", "archOffsetJ"):
            if key in fc and not is_num(fc[key]):
                errors.append(f"{where}.{key} 应为有限数值 (mm)")
        for key in ("routingClearance", "minimumBendRadius"):
            if key in fc and (not is_num(fc[key]) or fc[key] < 0):
                errors.append(f"{where}.{key} 应为非负长度 (mm)")
        diameter = fc.get("inspectionDiameter", 0)
        if not is_num(diameter) or diameter < 0:
            errors.append(f"{where}.inspectionDiameter 应为非负检查外径 (mm)")
        tension = fc.get("preloadForce", 0)
        scale = fc.get("restLengthScale", 1)
        mode = fc.get("stretchMode", "Force")
        if mode not in ("Length", "Scale", "Force"):
            errors.append(f"{where}.stretchMode 应为 Length、Scale 或 Force")
        if mode == "Length":
            value = fc.get("referenceLength")
            if not is_num(value) or value <= 0:
                errors.append(f"{where}.referenceLength 应为正的原长 (mm)")
            elif is_vec3(fc.get("localI")) and is_vec3(fc.get("localJ")):
                # 首尾直距是换算基准的下界。路径重采样和单元弦长由求解器复核。
                end_distance = math.hypot(*(fc["localJ"][k] - fc["localI"][k] for k in ("x", "y", "z")))
                if value <= .05 * end_distance:
                    errors.append(f"{where}.referenceLength 过短，须大于换算基准的 5%")
            if tension != 0 or scale != 1:
                errors.append(f"{where} 按原长输入时预张力应为 0，原长比应为 1")
        elif "referenceLength" in fc:
            errors.append(f"{where} 仅按原长输入时填写 referenceLength")
        if not is_num(tension) or tension < 0:
            errors.append(f"{where}.preloadForce 应为非负预张力 (N)")
        if not is_num(scale) or scale <= 0.05:
            errors.append(f"{where}.restLengthScale 应大于 0.05")
        elif is_num(tension) and tension > 0 and abs(scale - 1) > 1.e-12:
            errors.append(f"{where} 预张力和原长比只能指定一种，请将预张力设为 0 或原长比设为 1")
        path_points = fc.get("waypoints", [])
        routed = fc.get("routeMode") == "Waypoints"
        if not isinstance(path_points, list):
            errors.append(f"{where}.waypoints 应为数组")
            path_points = []
        if routed and not path_points:
            errors.append(f"{where}.waypoints 至少需要一个路径点")
        anchors = 0
        total = fc.get("referenceLength")
        previous_x, previous_s = fc.get("localI"), 0.0
        last_kept, last_fixed = previous_x, False
        for wi, wp in enumerate(path_points):
            label = f"{where}.waypoints[{wi}]"
            if not isinstance(wp, dict) or not is_vec3(wp.get("point")):
                errors.append(f"{label}.point 须为 {{x,y,z}} 坐标")
                continue
            xyz = wp["point"]
            kind = wp.get("clampMode", "Free")
            if kind not in ("Free", "Clamped", "Pinned"):
                errors.append(f"{label}.clampMode 应为 Free、Clamped 或 Pinned")
            clamp = kind in ("Clamped", "Pinned")
            if routed:
                anchors += int(clamp)
                check_ref("bodies", wp.get("bodyId", -1), f"{label}.bodyId", allow_ground=True)
                if is_vec3(last_kept) and math.hypot(*(xyz[k] - last_kept[k] for k in ("x", "y", "z"))) <= 1.e-6:
                    if clamp or last_fixed:
                        errors.append(f"{label} 夹具与相邻点重合")
                else:
                    last_kept, last_fixed = xyz, clamp
            if "materialStation" not in wp:
                continue
            if not clamp or not routed or mode != "Length" or fc.get("formulation", "CorotationalBeam") != "CorotationalBeam":
                errors.append(f"{label}.materialStation 只适用于按原长定义的共旋梁路径中夹")
            s = wp["materialStation"]
            if not is_num(s) or not is_num(total) or not previous_s < s < total:
                errors.append(f"{label}.materialStation 必须沿路径递增，在首末端原长范围内 (mm)")
                continue
            # 相邻指定材料点的直距是安装弦长和的下界，求解前再按离散节点完整复核。
            if is_vec3(previous_x) and s - previous_s <= .05 * math.hypot(*(xyz[k] - previous_x[k] for k in ("x", "y", "z"))):
                errors.append(f"{label}.materialStation 与前一已知材料点之间的原长过短")
            previous_x, previous_s = xyz, s
        last = fc.get("localJ")
        if previous_s > 0 and is_vec3(last) and total - previous_s <= .05 * math.hypot(*(last[k] - previous_x[k] for k in ("x", "y", "z"))):
            errors.append(f"{where} 末段原长过短")
        if last_fixed and is_vec3(last) and math.hypot(*(last[k] - last_kept[k] for k in ("x", "y", "z"))) <= 1.e-6:
            errors.append(f"{where} 中夹与末端重合")
        if routed and is_num(fc.get("elementCount", 10)) and anchors >= fc.get("elementCount", 10):
            errors.append(f"{where} 中夹至少需要 {anchors + 1} 个单元")
        check_ref("bodies", fc.get("bodyIId"), f"{where}.bodyIId", allow_ground=True)
        if fc.get("endConditionJ", "Clamped") != "Free":
            check_ref("bodies", fc.get("bodyJId"), f"{where}.bodyJId", allow_ground=True)

    for pc in md.get("pulleyCables", []):
        where = f"pulleyCables[{pc.get('id')}]"
        check_ref("bodies", pc.get("bodyIId"), f"{where}.bodyIId", allow_ground=True)
        check_ref("bodies", pc.get("bodyJId"), f"{where}.bodyJId", allow_ground=True)
        for pi, pv in enumerate(pc.get("pulleys", [])):
            if isinstance(pv, dict):
                check_ref("bodies", pv.get("bodyId", -1), f"{where}.pulleys[{pi}].bodyId", allow_ground=True)

    for em in md.get("electricMotors", []):
        where = f"electricMotors[{em.get('id')}]"
        check_ref("joints", em.get("targetJointId"), f"{where}.targetJointId")
        if em.get("controlMode") == "ExternalInverter":
            check_ref("inverters", em.get("inverterId", -1), f"{where}.inverterId")

    for name in ("hydraulicCylinders", "ehaActuators", "emaActuators"):
        for obj in md.get(name, []):
            if obj.get("extensionDirection", "AlongAxis") not in ("AlongAxis", "AgainstAxis"):
                errors.append(f"{name}[{obj.get('id')}] 伸出方向应为 AlongAxis 或 AgainstAxis")
    for item in md.get("autoFlexBodies", []):
        tol = item.get("interfaceMergeToleranceMm", .001)
        if not is_num(tol) or tol < 0:
            errors.append(f"autoFlexBodies[{item.get('id')}] 共点判定容差应为非负长度")
    for item in md.get("electroImports", []):
        kinds = ("Mechatronics", "Simulink", "FMU", "FMU2", "FMU3", "Custom")
        if item.get("modelKind") not in kinds and item.get("coSimType") not in kinds:
            errors.append(f"electroImports[{item.get('id')}] 请指定有效的 modelKind 或 coSimType")
    for sc in md.get("scenarios", []):
        where = f"scenarios[{sc.get('id')}]"
        at = sc.get("analysisType", "Dynamic")
        if at not in ANALYSIS_TYPES:
            errors.append(f"{where}.analysisType 非法: {at!r}")
        sub = sc.get("linearizedSubsteps", 0)
        if not is_num(sub) or sub!=int(sub) or not 0<=sub<=64:
            errors.append(f"{where}.linearizedSubsteps 须为 0 至 64 的整数")
        if sc.get("sequenceEnabled"):
            rows = sc.get("actionSequence", [])
            if not isinstance(rows, list) or not all(isinstance(row, dict) for row in rows):
                errors.append(f"{where}.actionSequence 须为对象数组")
                rows = []
            active = [r for r in rows if r.get("enabled", True)]
            if not active:
                errors.append(f"{where} 已启用动作时序，请提供动作")
            previous: dict[int, set[int]] = {}
            for i, action in enumerate(active):
                path = f"{where}.actionSequence(启用项 {i+1})"
                aid, pred = action.get("id"), action.get("afterId", -1)
                if type(aid) is not int or aid < 0 or aid in previous:
                    errors.append(f"{path}.id 应为非负且唯一的整数")
                    continue
                trigger = action.get("trigger", "Time")
                extra = action.get("afterIds", [])
                if not isinstance(extra, list) or any(type(x) is not int or x<0 for x in extra):
                    errors.append(f"{path}.afterIds 无效")
                    extra = []
                if type(pred) is not int or pred < -1 or (trigger == "After" and pred < 0 and not extra):
                    errors.append(f"{path}.afterId 无效或缺少前置动作")
                    pred = -1
                previous[aid] = set(extra) | ({pred} if pred >= 0 else set())
                for key, modes in (("join", ("All","Any")), ("timeBase", ("Local","Global")),
                                   ("profile", ("Cubic","Quintic")), ("finishMode", ("Time","Reached"))):
                    if key in action and action[key] not in modes:
                        errors.append(f"{path}.{key} 无效")
                if action.get("finishMode") == "Reached":
                    hold = action.get("settleTime",0)
                    limit = action.get("reachTimeout",1)
                    tol = action.get("endTolerance",.01)
                    if (not all(is_num(n) for n in (hold,limit,tol)) or
                            tol<=0 or limit<=0 or not 0<=hold<=limit):
                        errors.append(f"{path} 到位容差与超时需为正，稳定时长应在零至超时之间")
                check_ref("drives", action.get("driveId", -1), f"{path}.driveId")
                if not is_num(action.get("duration")) or action["duration"] <= 0 or not is_num(action.get("target")):
                    errors.append(f"{path} 需要正的 duration 和有限的 target")
                if trigger in ("AtLeast", "AtMost", "Formula"):
                    if not is_num(action.get("timeout")) or action["timeout"] <= 0 or not is_num(action.get("threshold")):
                        errors.append(f"{path} 需要正的 timeout 和有限的 threshold")
                    if trigger != "Formula":
                        check_ref("sensors", action.get("sensorId", -1), f"{path}.sensorId")
                    elif not action.get("condition") or not action.get("conditionUnit"):
                        errors.append(f"{path} 缺少条件表达式或单位")
                elif trigger not in ("Time", "After"):
                    errors.append(f"{path}.trigger 无效")
            # 多个前置动作共同构成有向图。任一完成也需要排除循环依赖。
            following = {a: [] for a in previous}
            for aid, deps in previous.items():
                for pred in deps:
                    if pred not in previous:
                        errors.append(f"{where} 动作 {aid} 的前置动作 {pred} 不存在或已停用")
                    else:
                        following[pred].append(aid)
            ready = [aid for aid,deps in previous.items() if not deps]
            while ready:
                pred = ready.pop()
                for aid in following[pred]:
                    previous[aid].discard(pred)
                    if not previous[aid]:
                        ready.append(aid)
            if any(previous.values()):
                errors.append(f"{where} 存在循环或不可达的前置动作")
        pm = sc.get("presetMode")
        if pm is not None and pm not in PRESET_MODES:
            errors.append(f"{where}.presetMode 非法: {pm!r}")
        et, dt = sc.get("endTime"), sc.get("stepSize")
        if not is_num(et) or et <= 0 or not is_num(dt) or dt <= 0:
            errors.append(f"{where}: endTime 与 stepSize 必须为正数")
        elif dt > et:
            warnings.append(f"{where}: stepSize ({dt}) 大于 endTime ({et})")

    return errors, warnings


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print("用法: python validate_motion_json.py <file.motion.json> [...] | --all-in-dir <dir>")
        return 2

    script_dir = Path(__file__).resolve().parent
    schema_path = script_dir / "motion-model.schema.json"
    schema = json.loads(schema_path.read_text(encoding="utf-8")) if schema_path.exists() else None

    targets: list[Path] = []
    if argv[1] == "--all-in-dir":
        root = Path(argv[2]) if len(argv) >= 3 else script_dir
        targets = sorted(root.glob("*.motion.json"))
    else:
        targets = [Path(p) for p in argv[1:]]

    if not targets:
        print("未找到任何待校验的 .motion.json 文件。")
        return 1

    total_fail = 0
    for target in targets:
        errs, warns = validate_file(target, schema)
        status = "PASS" if not errs else "FAIL"
        print(f"[{status}] {target.name} (errors={len(errs)}, warnings={len(warns)})")
        for w in warns:
            print(f"  [WARN] {w}")
        for e in errs:
            print(f"  [ERR]  {e}")
        if errs:
            total_fail += 1

    return 0 if total_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
