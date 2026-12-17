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
    "JointReaction", "DriveActuation", "Distance", "Angle",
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
    return isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v)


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


def validate_file(json_path: Path, schema: dict[str, Any] | None) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warnings: list[str] = []

    try:
        data = json.loads(json_path.read_text(encoding="utf-8"))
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

    for ct in md.get("contacts", []):
        where = f"contacts[{ct.get('id')}]"
        check_ref("bodies", ct.get("actionBodyId"), f"{where}.actionBodyId")
        check_ref("bodies", ct.get("baseBodyId"), f"{where}.baseBodyId")
        if ct.get("actionBodyId") == ct.get("baseBodyId"):
            errors.append(f"{where}: actionBodyId 与 baseBodyId 不能为同一运动体")
        cc = ct.get("contactCurve")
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

    for fc in md.get("flexibleCables", []):
        where = f"flexibleCables[{fc.get('id')}]"
        check_ref("bodies", fc.get("bodyIId"), f"{where}.bodyIId", allow_ground=True)
        if fc.get("endConditionJ", "Clamped") != "Free":
            check_ref("bodies", fc.get("bodyJId"), f"{where}.bodyJId", allow_ground=True)
        for wi, wp in enumerate(fc.get("waypoints", [])):
            if isinstance(wp, dict):
                check_ref("bodies", wp.get("bodyId", -1), f"{where}.waypoints[{wi}].bodyId", allow_ground=True)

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

    for sc in md.get("scenarios", []):
        where = f"scenarios[{sc.get('id')}]"
        at = sc.get("analysisType", "Dynamic")
        if at not in ANALYSIS_TYPES:
            errors.append(f"{where}.analysisType 非法: {at!r}")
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
