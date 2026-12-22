"""从工程输入构造试验装配。uv run --no-project --python 3.12 --with cadquery-ocp --with numpy tools/make_measurement_assemblies.py wheel

每个导出的 STEP 实体对应一个实例，同时保存名称、显示色与运动体编号。
使用解析曲面，载荷与运动单位为 N、mm、s、°。不修改原试验给定的质量属性。
"""
from __future__ import annotations

import argparse
import json
import math
import os
from collections import defaultdict
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from OCP.gp import gp_Ax1, gp_Ax2, gp_Dir, gp_Pnt, gp_Trsf, gp_Vec
from OCP.BRep import BRep_Builder
from OCP.BRepAlgoAPI import BRepAlgoAPI_Cut, BRepAlgoAPI_Fuse, BRepAlgoAPI_Common
from OCP.BRepBuilderAPI import (BRepBuilderAPI_MakePolygon, BRepBuilderAPI_MakeFace, BRepBuilderAPI_MakeWire,
                               BRepBuilderAPI_MakeEdge, BRepBuilderAPI_Transform)
from OCP.BRepCheck import BRepCheck_Analyzer
from OCP.BRepPrimAPI import (BRepPrimAPI_MakeBox, BRepPrimAPI_MakeCylinder, BRepPrimAPI_MakeTorus,
                            BRepPrimAPI_MakeCone, BRepPrimAPI_MakeSphere, BRepPrimAPI_MakePrism, BRepPrimAPI_MakeRevol)
from OCP.BRepGProp import BRepGProp
from OCP.BRepBndLib import BRepBndLib
from OCP.Bnd import Bnd_Box
from OCP.GProp import GProp_GProps
from OCP.GC import GC_MakeArcOfCircle
from OCP.IFSelect import IFSelect_RetDone
from OCP.STEPControl import STEPControl_Writer, STEPControl_Reader, STEPControl_AsIs
from OCP.TopAbs import TopAbs_SOLID
from OCP.TopExp import TopExp_Explorer
from OCP.TopoDS import TopoDS_Compound

ROOT = Path(__file__).resolve().parents[1] / "docs/examples/measurement"
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
SILVER = (184, 196, 204)
ALLOY = (211, 218, 220)
POLISHED = (224, 230, 231)
STEEL = (100, 123, 143)
BASE = (75, 95, 113)
GUN = (54, 69, 79)
SLATE = (81, 125, 158)
BLUE = (45, 109, 155)
COPPER = (185, 117, 55)
AMBER = (225, 153, 53)
OCHRE = (201, 122, 49)
RED = (169, 73, 56)
TEAL = (53, 142, 139)
DARK = (39, 48, 54)
RUBBER = (56, 62, 68)
EDGE = (71, 76, 80)


def read(name):
    return json.loads((ROOT/name).read_text(encoding="utf-8-sig"))


def save(name, value):
    path = ROOT/name
    txt = json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
    if not path.exists() or path.read_text(encoding="utf-8") != txt:
        path.write_text(txt, encoding="utf-8", newline="\n")


def xyz(x=0., y=0., z=0.):
    return {k: round(float(v), 12) for k, v in zip("xyz", (x, y, z))}


def arr(point):
    return np.asarray(point, dtype=float)


def unit(v):
    return arr(v)/np.linalg.norm(v)


def cyl(p, axis, radius, length):
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(*p), gp_Dir(*axis)), radius, length).Shape()


def bar(a, b, radius):
    d = arr(b)-a
    return cyl(a, unit(d), radius, np.linalg.norm(d))


def box(p, size):
    return BRepPrimAPI_MakeBox(gp_Pnt(*p), *size).Shape()


def sphere(c, r):
    return BRepPrimAPI_MakeSphere(gp_Pnt(*c), r).Shape()


def prism(points, vec):
    polygon = BRepBuilderAPI_MakePolygon()
    for p in points:
        polygon.Add(gp_Pnt(*p))
    polygon.Close()
    return BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(polygon.Wire()).Face(), gp_Vec(*vec)).Shape()


def machined(p, size, bevel):
    """四角倒角的安装板。"""
    a, b, h = size
    t = bevel
    return prism([arr(p)+(u, v, 0) for u, v in [
        (t, 0), (a-t, 0), (a, t), (a, b-t), (a-t, b), (t, b), (0, b-t), (0, t)]], (0, 0, h))


def rotate(shape, center, axis, angle):
    t = gp_Trsf()
    t.SetRotation(gp_Ax1(gp_Pnt(*center), gp_Dir(*axis)), math.radians(angle))
    return BRepBuilderAPI_Transform(shape, t, True).Shape()


def translate(shape, offset):
    t = gp_Trsf()
    t.SetTranslation(gp_Vec(*offset))
    return BRepBuilderAPI_Transform(shape, t, True).Shape()


def combine(op, base, *others):
    for other in others:
        a = op(base, other)
        if not a.IsDone():
            raise RuntimeError("实体运算失败")
        a.SimplifyResult()
        base = a.Shape()
    return base


def cut(base, *others):
    return combine(BRepAlgoAPI_Cut, base, *others)


def fuse(base, *others):
    return combine(BRepAlgoAPI_Fuse, base, *others)


def tube(p, axis, inner, outer, length):
    return cut(cyl(p, axis, outer, length), cyl(arr(p)-unit(axis), axis, inner, length+2))


def band(c, axis, radius, section):
    return BRepPrimAPI_MakeTorus(gp_Ax2(gp_Pnt(*c), gp_Dir(*axis)), radius, section).Shape()


def hex_head(p, axis, r, height):
    u = np.cross(unit(axis), X if abs(unit(axis)[0]) < .9 else Y)
    u = unit(u)
    v = np.cross(unit(axis), u)
    return prism([arr(p)+r*(math.cos(t)*u+math.sin(t)*v) for t in np.arange(6)*math.pi/3], unit(axis)*height)


def volume(shape):
    props = GProp_GProps()
    BRepGProp.VolumeProperties_s(shape, props)
    return props


class Assembly:
    def __init__(self):
        self.items = []

    def part(self, owner, label, shape, color=SILVER, transparency=0):
        it = TopExp_Explorer(shape, TopAbs_SOLID)
        if not it.More():
            raise ValueError(f"{label} 缺少实体")
        solid = it.Current()
        it.Next()
        if it.More() or not BRepCheck_Analyzer(solid).IsValid() or not volume(solid).Mass() > 1.e-6:
            raise ValueError(f"{label} 应为单个封闭实体")
        self.items.append((owner, label, solid, color, transparency))

    def write(self, name, models, *, up="Z", primary=True):
        out = TopoDS_Compound()
        builder = BRep_Builder()
        builder.MakeCompound(out)
        parts = []
        bindings = defaultdict(list)
        for idx, (bid, label, solid, rgb, transparent) in enumerate(self.items, 1):
            builder.Add(out, solid)
            props = volume(solid)
            centroid = props.CentreOfMass()
            item = dict(partId=idx, occurrence=str(idx), name=label, color=list(rgb),
                        volumeMm3=round(props.Mass(), 6), centroidMm=xyz(*centroid.Coord()),
                        sourcePose=[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1])
            if transparent:
                item["transparency"] = transparent
            parts.append(item)
            if bid is not None:
                bindings[bid].append(idx)
        with TemporaryDirectory(dir=ROOT) as stage:
            tmp = Path(stage)/"assembly.step"
            writer = STEPControl_Writer()
            if writer.Transfer(out, STEPControl_AsIs) != IFSelect_RetDone or writer.Write(str(tmp)) != IFSelect_RetDone:
                raise RuntimeError(name)
            # 写入 STEP 后重新导入。相切圆柱等布尔结果在交换精度下可能变成不闭合的壳。
            reader = STEPControl_Reader()
            if reader.ReadFile(str(tmp)) != IFSelect_RetDone or not reader.TransferRoots():
                raise RuntimeError(f"{name} 重读失败")
            reloaded = reader.OneShape()
            solids = TopExp_Explorer(reloaded, TopAbs_SOLID)
            for item in parts:
                if not solids.More() or not BRepCheck_Analyzer(solids.Current()).IsValid():
                    raise ValueError(f"{name} 交换后几何无效，检查 {item['name']}")
                solids.Next()
            if solids.More():
                raise ValueError(f"{name} STEP 重读后零件数量不一致")
            os.replace(tmp, ROOT/name)
        exchange = dict(stepFile=name, parts=parts, instanceOrder="step", upAxis=up,
                        bindings=[dict(bodyId=k, partIds=v) for k, v in bindings.items()])
        directory = read("练习目录.json")
        for model in models:
            filename = model+".motion.json"
            data = read(filename)
            owners = {b["id"] for b in data["motionData"]["bodies"]}
            if set(bindings) != owners:
                raise ValueError(f"{model} 部件归属不匹配 {owners} {list(bindings)}")
            data["geometryExchange"] = exchange
            save(filename, data)
            hit = next((d for d in directory if d["model"] == filename), None)
            if primary:
                if hit is None:
                    raise ValueError("请先登记 "+filename)
                hit["files"] = [x for x in hit.get("files", []) if not x.endswith(".step")]+[name]
        save("练习目录.json", directory)
        print(f"{name} 共 {len(parts)} 个实体，{len(bindings)} 个运动体，{(ROOT/name).stat().st_size//1024} KiB", flush=True)


def tyre_shape(c, r, half_width, rim, smooth=False):
    """通过封闭截面回转得到带胎肩、胎侧、轮缘座和排水槽的轮胎。轴向为 Y。"""
    h = half_width
    def at(axial, radial):
        return gp_Pnt(*tuple(arr(c)+(radial, axial, 0)))
    wire = BRepBuilderAPI_MakeWire()
    start = (-.84*h, rim)
    last = at(*start)

    def path(p, mid=None):
        nonlocal last
        end = at(*p)
        if mid:
            arc = GC_MakeArcOfCircle(last, at(*mid), end).Value()
            wire.Add(BRepBuilderAPI_MakeEdge(arc).Edge())
        else:
            wire.Add(BRepBuilderAPI_MakeEdge(last, end).Edge())
        last = end
    thickness = r-rim
    path((-.98*h, rim+.62*thickness), (-1.02*h, rim+.32*thickness))
    path((-.71*h, r-.018*r), (-.89*h, r-.063*r))
    path((-.6*h, r), (-.665*h, r-.005*r))
    for a in ([-.27, .27] if smooth else [-.43, -.15, .15, .43]):
        path(((a-.047)*h, r))
        path(((a-.036)*h, r-.032*r))
        path(((a+.036)*h, r-.032*r))
        path(((a+.047)*h, r))
    path((.6*h, r))
    path((.71*h, r-.018*r), (.665*h, r-.005*r))
    path((.98*h, rim+.62*thickness), (.89*h, r-.063*r))
    path((.84*h, rim), (1.02*h, rim+.32*thickness))
    path(start)
    return BRepPrimAPI_MakeRevol(BRepBuilderAPI_MakeFace(wire.Wire()).Face(),
                                  gp_Ax1(gp_Pnt(*c), gp_Dir(*Y)), 2*math.pi).Shape()


def add_wheel(a, owner, center, r, width, name, aircraft=False):
    h = width*.5
    x, y, z = center
    rim = .56*r
    a.part(owner, name+" 充气胎", tyre_shape(center, r, h, rim, aircraft), RUBBER)
    a.part(owner, name+" 轮辋", tube((x, y-.84*h, z), Y, rim-.036*r, rim, 1.68*h), ALLOY)
    for side, sign in [("外", -1), ("内", 1)]:
        a.part(owner, name+" "+side+"轮缘", tube((x, y+sign*.84*h, z), (0, sign, 0),
                                             rim-.04*r, rim+.027*r, .066*h), POLISHED)
        a.part(owner, name+" "+side+"胎侧保护筋", band((x, y+sign*1.015*h, z), Y, .71*r, r*.009), EDGE)
    # 不封住轮辋中间的轻量化孔。背后的刹车盘从孔内可见。
    web = tube((x, y-.54*h, z), Y, .19*r, rim-.036*r, .20*h)
    for theta in range(0, 360, 45):
        tool = cyl((x, y-.65*h, z+.373*r), Y, .098*r, .5*h)
        web = cut(web, rotate(tool, center, Y, theta))
    a.part(owner, name+" 轮心辐板", web, SILVER)
    a.part(owner, name+" 轴承座", tube((x, y-.72*h, z), Y, .10*r, .19*r, 1.34*h), STEEL)
    a.part(owner, name+" 外压盖", cyl((x, y-.78*h, z), Y, .134*r, .06*h), POLISHED)
    a.part(owner, name+" 制动盘", tube((x, y+.09*h, z), Y, .19*r, .47*r, .115*h), GUN)
    a.part(owner, name+" 摩擦环", tube((x, y+.06*h, z), Y, .35*r, .46*r, .03*h), STEEL)
    for i, angle in enumerate(range(0, 360, 60), 1):
        tool = hex_head((x, y-.72*h, z+.164*r), (0, -1, 0), .021*r, .07*h)
        a.part(owner, f"{name} 轮毂螺母 {i}", rotate(tool, center, Y, angle), ALLOY)


def wheel():
    a = Assembly()
    fixture, hub = 0, 1
    d = read("wheel-100.motion.json")
    tire, road = d["pluginExtensions"]["vehicle"]["entities"]
    r = tire["params"]["unloadedRadiusMm"]
    p = tire["hardpointOrigin"]
    z = p["z"]
    add_wheel(a, hub, (0, 0, z), r, 215, "试验轮")
    a.part(hub, "悬臂心轴", cyl((0, -77.4, z), Y, r*.10, 357.4), SILVER)
    a.part(hub, "轴承挡肩", tube((0, 118, z), Y, r*.10, 53, 30), AMBER)
    a.part(hub, "移动轴箱", machined((-95, 210, z-68), (190, 90, 136), 16), BLUE)
    a.part(hub, "箱体端盖", tube((0, 184, z), Y, r*.10, 62, 26), STEEL)
    a.part(hub, "加载杆", cyl((0, 254, z+68), Z, 26, 127), POLISHED)
    a.part(hub, "测力环", tube((0, 254, z+92), Z, 26, 51, 31), AMBER)
    # 轮心沿两柱上下移动。作动杆的长度留出行程，不改变轮心位置。
    a.part(fixture, "加载架横梁", machined((-192, 182, 738), (384, 144, 58), 24), SLATE)
    a.part(fixture, "立柱座", machined((-205, 179, 0), (410, 150, 61), 20), STEEL)
    a.part(fixture, "垂向加载缸", cyl((0, 254, 475), Z, 57, 263), BLUE)
    for i, level in enumerate((475, 706), 1):
        a.part(fixture, f"缸体法兰 {i}", tube((0, 254, level), Z, 57, 68, 32), ALLOY)
    for i, sx in enumerate([-1, 1], 1):
        x = sx*137
        a.part(fixture, f"导向柱 {i}", cyl((x, 254, 61), Z, 23, 677), SILVER)
        a.part(fixture, f"压紧螺母 {i}", hex_head((x, 254, 796), Z, 36, 21), GUN)
        a.part(hub, f"滑套 {i}", tube((x, 254, z-78), Z, 23, 35, 156), STEEL)
        a.part(hub, f"连接耳 {i}", box((min(sx*94, sx*110), 237, z-56), (16, 34, 112)), BLUE)
    a.part(fixture, "试验平台", machined((-710, -383, -72), (1420, 766, 50), 38), BASE)
    a.part(fixture, "平整道面", machined((-680, -355, -22), (1360, 710, 22), 24), (114, 124, 130))
    for i, sy in enumerate((-1, 1), 1):
        a.part(fixture, f"道面边线 {i}", box((-652, -302 if sy < 0 else 286, 0), (1304, 16, .4)), (227, 229, 218))
        for j, sx in enumerate((-1, 1), 1):
            a.part(fixture, f"平台锚栓 {i}-{j}", hex_head((sx*635, sy*330, 0), Z, 14, 9), SILVER)
    for i in range(13):
        length = 32 if i % 3 == 0 else 17
        a.part(fixture, f"行程基准刻线 {i+1}", box((-602+i*100, -274, 0), (5, length, .5)), AMBER)
    a.write("wheel-rig.step", ["wheel-100", "wheel-200"])


def base_plate(a, bid, x0, y0, x1, y1, z=-28, thick=8, chamfer=7):
    base = machined((x0, y0, z-thick), (x1-x0, y1-y0, thick), chamfer)
    for i, x in enumerate((x0+chamfer*1.45, x1-chamfer*1.45)):
        for j, y in enumerate((y0+chamfer*1.45, y1-chamfer*1.45)):
            r = chamfer*.51
            base = cut(base, cyl((x, y, z-thick-1), Z, r*.78, thick+2))
            a.part(bid, f"安装螺栓 {i*2+j+1}", hex_head((x, y, z), Z, r*1.25, r*.9), SILVER)
    a.part(bid, "台架安装板", base, BASE)


def link(a, owner, label, p, q, axis, outer, inner, h, color):
    p, q, n = arr(p), arr(q), unit(axis)
    side = unit(np.cross(q-p, n))*.65*outer
    web = prism([p+side, q+side, q-side, p-side], n*h)
    shape = fuse(web, cyl(p, n, outer, h), cyl(q, n, outer, h))
    shape = cut(shape, cyl(p-n, n, inner, h+2), cyl(q-n, n, inner, h+2))
    a.part(owner, label, shape, color)


def instruments():
    for model in ("measurement-load", "pid-measurement", "sequence", "interlock"):
        a = Assembly()
        lever = model in ("sequence", "interlock")
        vertical = model == "measurement-load"
        base_plate(a, 0, -46, -43, 196, 196 if lever or vertical else 46, z=-30)
        # X 向测量台，端点为 (0,0,0) 与 (100,0,0)。两侧导轨独立于负载。
        for sign in [-1, 1]:
            y = sign*16
            a.part(0, f"测量轨道 {sign//2+2}", box((21, y-3, -30), (138, 6, 10)), SILVER)
        a.part(1, "直线滑座 B", machined((80, -22, -20), (40, 44, 12), 4), BLUE)
        if lever:
            block = cut(box((85, -16, -8), (30, 32, 24)), cyl((84, 0, 0), X, 7, 32))
            a.part(1, "锁销导套", block, BLUE)
            a.part(1, "锁止销", cyl((55, 0, 0), X, 7, 86), AMBER)
            a.part(0, "退锁缸安装座", machined((145, -21, -30), (31, 42, 20), 4), STEEL)
            a.part(0, "退锁作动器", tube((127, 0, 0), X, 7, 15, 55), STEEL)
            a.part(0, "销端导向环", tube((124, 0, 0), X, 7, 13, 3), COPPER)
            a.part(0, "转动支座", cyl((0, 150, -30), Z, 29, 19), STEEL)
            a.part(0, "主铰轴", cyl((0, 150, -11), Z, 10, 27), SILVER)
            link(a, 2, "回转支臂", (0, 150, -9), (38, 0, -9), Z, 19, 10, 18, OCHRE)
            a.part(2, "锁孔衬套", tube((38, 0, -12), Z, 7, 10, 24), ALLOY)
            a.part(0, "主轴压盖", cyl((0, 150, 16), Z, 17, 5), POLISHED)
            a.part(0, "转轴压紧螺栓", hex_head((0, 150, 21), Z, 8, 6), GUN)
            if model == "interlock":
                a.part(0, "第二保险销", cyl((38, 0, -30), Z, 6.9, 50), RED)
                a.part(0, "保险销端盖", cyl((38, 0, 20), Z, 11, 4), RED)
        else:
            a.part(0, "基准销座 A", machined((-14, -14, -30), (28, 28, 22), 4), SLATE)
            a.part(0, "基准销", cyl((0, 0, -8), Z, 8, 21), COPPER)
            a.part(1, "位移测头", cyl((100, 0, -8), Z, 10, 19), AMBER)
            a.part(1, "测头压盖", cyl((100, 0, 11), Z, 8, 3), ALLOY)
            a.part(1, "测量杆", cyl((6, 0, 0), X, 3.5, 86), SILVER)
            a.part(1, "驱动杆", cyl((109, 0, 0), X, 5, 38), POLISHED)
            a.part(0, "驱动支架", machined((145, -16, -30), (32, 32, 20), 4), STEEL)
            a.part(0, "驱动缸", tube((132, 0, 0), X, 5, 13, 50), TEAL)
            a.part(0, "驱动端法兰", tube((130, 0, 0), X, 5, 16, 4), STEEL)
            if vertical:
                a.part(0, "加载缸下支座", machined((-23, 21, -30), (46, 42, 15), 5), STEEL)
                a.part(0, "加载缸", tube((0, 19, 0), Y, 7, 18, 69), SLATE)
                a.part(0, "缸底连接杆", cyl((0, 6, 0), Y, 6, 13), SILVER)
                for i, y in enumerate((18, 83), 1):
                    a.part(0, f"缸体端盖 {i}", tube((0, y, 0), Y, 7, 21, 5), STEEL)
                a.part(2, "活塞杆", cyl((0, 60, 0), Y, 7, 81), POLISHED)
                for sign in (-1, 1):
                    a.part(0, f"受力端轨道 {sign//2+2}", box((sign*17-3, 102, -30), (6, 72, 10)), SILVER)
                a.part(2, "受力滑台 C", machined((-24, 130, -20), (48, 40, 12), 5), TEAL)
                a.part(2, "受力耳座", cyl((0, 150, -8), Z, 12, 18), OCHRE)
                a.part(2, "耳座销", cyl((0, 150, 10), Z, 7, 4), SILVER)
                a.part(2, "拉压力传感环", tube((0, 113, 0), Y, 7, 13, 10), COPPER)
        a.write(model+".step", [model, "timeout"] if model == "sequence" else [model])


def specimens():
    a = Assembly()
    base_plate(a, 0, -36, -32, 26, 32, z=-21, thick=7, chamfer=5)
    a.part(0, "试件托架", machined((-18, -17, -21), (30, 34, 11), 3), SLATE)
    a.part(0, "下夹具", box((-14, -14, -10), (19, 28, 6)), STEEL)
    a.part(0, "上夹具", box((-14, -14, 4), (19, 28, 6)), STEEL)
    for i, y in enumerate((-9, 9), 1):
        a.part(0, f"紧固件 {i}", cyl((-7, y, -4), Z, 2.5, 8), SILVER)
        a.part(0, f"夹紧螺母 {i}", hex_head((-7, y, 10), Z, 3.9, 3.2), ALLOY)
    a.part(1, "矩形悬臂试件", box((0, -5, -4), (90, 10, 8)), AMBER)
    a.write("modal-beam.step", [f"beam-{i}" for i in range(4)])

    a = Assembly()
    base_plate(a, 0, -45, -44, 45, 44, z=-36)
    a.part(0, "法兰支座", cyl((0, 0, -36), Z, 30, 20), SLATE)
    a.part(0, "支座端盖", cyl((0, 0, -16), Z, 24, 8), SILVER)
    a.part(0, "转轴", cyl((0, 0, -8), Z, 10, 24), GUN)
    link(a, 1, "偏置载荷力臂", (0, 0, -8), (100, 0, -8), Z, 17, 10, 16, BLUE)
    a.part(1, "加载衬套", tube((100, 0, -11), Z, 6, 10, 22), COPPER)
    a.part(1, "压紧螺母", hex_head((0, 0, 16), Z, 12, 7), SILVER)
    a.write("support-moment.step", ["support-moment"])

    a = Assembly()
    base_plate(a, 0, -62, -56, 62, 56, z=-58)
    a.part(0, "轴承座", tube((0, 0, -58), Z, 16, 35, 32), STEEL)
    a.part(0, "摩擦衬套", tube((0, 0, -58), Z, 13, 16, 38), COPPER)
    a.part(1, "试验轴", cyl((0, 0, -56), Z, 13, 104), SILVER)
    a.part(1, "摩擦转盘", tube((0, 0, -10), Z, 13, 52, 20), SLATE)
    a.part(1, "压环", tube((0, 0, 10), Z, 13, 26, 9), ALLOY)
    a.part(1, "轴端标记", box((-3, -3, 48), (15, 6, 2)), AMBER)
    for i, t in enumerate(range(0, 360, 60), 1):
        a.part(1, f"紧固螺钉 {i}", rotate(hex_head((38, 0, 10), Z, 5, 4), (0, 0, 0), Z, t), SILVER)
    a.write("joint-friction.step", ["joint-friction"])


def actuators():
    a = Assembly()
    base_plate(a, 1, -453, -206, 453, 310, -92, 29, 24)
    for x, y, bid, prefix, col in ((0, 200, 2, "液压", BLUE), (-300, 150, 4, "机电", TEAL)):
        bottom = -28 if x == 0 else -115
        a.part(1, prefix+"作动器座", machined((x-60, bottom, -92), (120, 126, 56), 14), STEEL)
        a.part(1, prefix+"缸体", tube((x, bottom, 0), Y, 18, 44, 115), col)
        a.part(1, prefix+"前端盖", tube((x, bottom+115, 0), Y, 18, 49, 12), SILVER)
        a.part(1, prefix+"后端盖", cyl((x, bottom-13, 0), Y, 49, 13), BASE)
        if bid == 4:
            a.part(1, "丝杠电机", cyl((x, bottom-63, 0), Y, 38, 50), GUN)
        else:
            for i, delta in enumerate((8, 105), 1):
                a.part(1, f"液压油口 {i}", cyl((x, bottom+delta, 40), Z, 10, 20), COPPER)
                a.part(1, f"接头螺母 {i}", hex_head((x, bottom+delta, 60), Z, 13, 11), ALLOY)
        a.part(bid, prefix+"推杆", cyl((x, bottom+57, 0), Y, 18, y-86-bottom), POLISHED)
        a.part(bid, prefix+"负载滑台", machined((x-72, y-29, -76), (144, 58, 26), 9), col)
        a.part(bid, prefix+"推杆耳片", machined((x-31, y-29, -50), (62, 58, 76), 8), col)
        a.part(bid, prefix+"端部销轴", cyl((x, y, 26), Z, 16, 14), AMBER)
        for i, dx in enumerate((-54, 54), 1):
            a.part(1, f"{prefix}直线导轨 {i}", box((x+dx-8, 104 if bid == 2 else 36, -92),
                                                       (16, 173 if bid == 2 else 241, 16)), ALLOY)
    a.part(1, "伺服电机", cyl((300, 0, -92), Z, 66, 73), BASE)
    disk = cyl((300, 0, -19), Z, 104, 38)
    for t in range(0, 360, 60):
        disk = cut(disk, rotate(cyl((300, 72, -22), Z, 17, 46), (300, 0, 0), Z, t))
    a.part(3, "负载惯量盘", disk, SILVER)
    a.part(3, "电机轮毂", cyl((300, 0, 19), Z, 45, 25), BLUE)
    a.part(3, "盘角度标记", box((322, -5, 44), (21, 10, 3)), AMBER)
    a.part(1, "伺服摆臂台座", cyl((0, -120, -92), Z, 52, 76), SLATE)
    a.part(1, "枢轴", cyl((0, -120, -16), Z, 15, 38), GUN)
    link(a, 5, "闭环伺服摆臂", (0, -120, -16), (173, -120, -16), Z, 29, 15, 32, OCHRE)
    a.part(5, "摆臂耳销", cyl((173, -120, -18), Z, 15, 42), ALLOY)
    a.write("actuator-rig.step", ["actuator-feedback"])


def linked(origin, *sources):
    return dict(source=xyz(*origin),joints=[
        dict(id=i,origin=xyz(*base),factor=float(scale)) for i,base,scale in sources])


def adjustable(name, a, rules):
    doc = read(name+".motion.json")
    ids = {spec[1]: i for i,spec in enumerate(a.items,1)}
    written = set()
    bindings = []
    for labels, start, end in rules:
        part_ids = [ids[label] for label in labels]
        if written.intersection(part_ids):
            raise ValueError("重复的零件定位")
        written.update(part_ids)
        placement = dict(partIds=part_ids,origin=start)
        if end:
            placement["toward"] = end
        bindings.append(placement)
    doc["geometryExchange"]["jointPlacements"] = bindings
    doc["motionData"]["designOptimization"].pop("result", None)
    save(name+".motion.json",doc)


def rod_ends(a,bid,label,p,q,r=10):
    u=unit(arr(q)-p)
    for i,(c,n) in enumerate(((p,u),(q,-u)),1):
        shell=cut(sphere(c,r*1.25),sphere(c,.86*r))
        shell=combine(BRepAlgoAPI_Common,shell,box(arr(c)+(-2*r,-2*r,-.38*r),(4*r,4*r,1.36*r)))
        a.part(bid,f"{label} 杆端轴承 {i}",shell,AMBER)
        a.part(bid,f"{label} 调节螺母 {i}",cut(hex_head(arr(c)+n*r*1.65,n,.7*r,.55*r),
                                             bar(arr(c)+n*r*1.6,arr(c)+n*r*2.25,3.71)),STEEL)
        a.part(bid,f"{label} 连接段 {i}",bar(arr(c)+n*r*1.04,arr(c)+n*r*2.7,.37*r),SILVER)
    a.part(bid,label+" 调节杆",bar(arr(p)+u*27,arr(p)+u*109,4.3),SILVER)
    a.part(bid,label+" 外套",tube(arr(q)-u*105,u,4.36,6.3,78),TEAL)
    a.part(bid,label+" 压紧圈",tube(arr(q)-u*105,u,6.35,7.6,6),STEEL)


def spatial():
    a=Assembly()
    p=(60,0,0)
    q=(180,40,60)
    base_plate(a,0,-59,-58,252,112,-42,13,9)
    a.part(0,"曲柄座",cyl((0,0,-42),Z,29,22),STEEL)
    a.part(0,"曲柄轴",cyl((0,0,-20),Z,9,23),SILVER)
    plate=fuse(box((0,-11,-20),(66,22,11)),cyl((0,0,-20),Z,17,11),cyl((66,0,-20),Z,11,11))
    slot=fuse(box((41,-5,-21),(25,10,13)),cyl((41,0,-21),Z,5,13),cyl((66,0,-21),Z,5,13))
    a.part(1,"主动曲柄",cut(plate,slot,cyl((0,0,-21),Z,9,13)),BLUE)
    a.part(1,"曲柄销衬套",tube((60,0,-20),Z,4,4.94,11),STEEL)
    a.part(1,"曲柄压板",tube((60,0,-23),Z,4.1,9,3),SILVER)
    a.part(1,"球销螺母",hex_head((60,0,-28),Z,7,5),GUN)
    a.part(1,"球头销 A",cyl((60,0,-23),Z,4,17),SILVER)
    a.part(1,"球头 A",sphere(p,8.5),SILVER)
    a.part(1,"轴端螺母",hex_head((0,0,3),Z,11,6),GUN)
    rod_ends(a,2,"空间拉杆",p,q)
    for i,x in enumerate((91,216),1):
        for j,y in enumerate((-34,82),1):
            a.part(0,f"高架立柱 {i}-{j}",machined((x,y,-42),(16,17,158),3),STEEL)
            a.part(0,f"立柱螺栓 {i}-{j}",hex_head((x+8,y+8,128),Z,5,4),SILVER)
        a.part(0,f"导轨横梁 {i}",machined((x-2,-34,116),(20,133,12),3),SLATE)
    for i,y in enumerate((22,58),1):
        a.part(0,f"直线导轨 {i}",box((89,y-4,106),(145,8,10)),SILVER)
    a.part(3,"导向滑块",machined((160,11,90),(40,58,16),6),BLUE)
    a.part(3,"球销座 B",cyl((180,40,77),Z,12,13),STEEL)
    a.part(3,"球头销 B",cyl((180,40,66),Z,4,11),SILVER)
    a.part(3,"球头 B",sphere(q,8.5),POLISHED)
    a.write("spatial-rod.step",["spatial-rod"])
    start=linked(p,(1,p,1))
    end=linked(q,(2,q,1))
    adjustable("spatial-rod",a,[
        (["曲柄销衬套","曲柄压板","球销螺母","球头销 A","球头 A"],start,None),
        (["空间拉杆 "+s for s in ["杆端轴承 1","调节螺母 1","连接段 1","调节杆"]],start,end),
        (["球销座 B","球头销 B","球头 B"],end,None),
        (["空间拉杆 "+s for s in ["杆端轴承 2","调节螺母 2","连接段 2","外套","压紧圈"]],end,start)])


def register(n, title, group, feature, steps, expected, manual, data, files=None):
    directory = read("练习目录.json")
    filename = n+".motion.json"
    entry = dict(title=title, group=group, model=filename, feature=feature, files=files or [],
                 manual=manual, steps=steps, expected=expected)
    for i, old in enumerate(directory):
        if old["model"] == filename:
            if old.get("page"):
                entry["page"] = old["page"]
            directory[i] = entry
            break
    else:
        directory.append(entry)
    save("练习目录.json", sorted(directory, key=lambda e: e["title"]))
    save(filename, data)


def body(i, name, center, mass, principal):
    return dict(id=i, name=name, isFixed=i == 0, centerOfMass=xyz(*center), mass=mass,
                inertia=list(principal)+[0, 0, 0], isCustomMassProps=True, inertiaConvention="tensor", enabled=True)


def joint(i, name, base, action, kind, pos, axis):
    return dict(id=i, name=name, enabled=True, baseBodyId=base, actionBodyId=action,
                jointType=kind, origin=xyz(*pos), axis=xyz(*axis))


def motor(i, name, j, rotary=True, expr="0"):
    return dict(id=i, name=name, enabled=True, targetJointId=j, targetType="Joint", controlMode="Position",
                motionType="Rotation" if rotary else "Translation", expression=expr)


def landing():
    # 收上状态起步。上下锁作动销、两侧舱门及缓冲支柱分别由四个关节驱动。
    b = [body(0, "起落架舱框", (400, 0, 0), 118, (6.6e6, 19.e6, 22.e6)),
         body(1, "收上锁销", (120, 97, 0), 1.2, (2610, 116, 2610)),
         body(2, "左舱门", (452, -126, -241), 9.2, (47936, 1080300, 1123400)),
         body(3, "右舱门", (452, 126, -241), 9.2, (47936, 1080300, 1123400)),
         body(4, "主支柱和双轮", (502, 0, 0), 84., (1272000, 7992000, 8240000))]
    j = [joint(0, "锁销导向", 0, 1, "Translational", (120, 97, 0), Y),
         joint(1, "左舱门铰链", 0, 2, "Revolute", (0, -246, -244), X),
         joint(2, "右舱门铰链", 0, 3, "Revolute", (0, 246, -244), X),
         joint(3, "主支柱耳轴", 0, 4, "Revolute", (0, 0, 0), Y)]
    d = [motor(0, "开锁行程", 0, False), motor(1, "左门转角", 1), motor(2, "右门转角", 2),
         motor(3, "收放转角", 3)]
    def stage(i, label, drive, target, dur, prev=None, delay=0., absolute=False, **kw):
        row = dict(id=i, name=label, driveId=drive, duration=dur, target=target, relative=False,
                   trigger="After" if prev else "Time", start=delay,
                   timeBase="Global" if not prev or absolute else "Local",
                   afterId=prev[0] if prev else -1, afterIds=prev or [], join="All",
                   profile="Quintic", finishMode="Reached", endTolerance=.05 if drive else .1,
                   settleTime=.02 if drive == 3 else .01, reachTimeout=.18)
        row.update(kw)
        return row

    seq = [stage(1, "解除收上锁", 0, 65, .20, delay=.05),
           stage(2, "开启左门", 1, -92., .42, [1]),
           stage(3, "开启右门", 2, 92., .42, [1], .30, absolute=True),
           stage(4, "放下支柱", 3, 90., .98, [2, 3], .02),
           stage(5, "收回支柱", 3, 0., .98, [4], trigger="Formula", condition="tau",
                 threshold=.45, conditionUnit="s", timeout=.6, dwell=0., hysteresis=0.),
           stage(6, "关闭左门", 1, 0., .42, [5], .02),
           stage(7, "关闭右门", 2, 0., .42, [5], .02),
           stage(8, "收上锁定", 0, 0., .20, [6, 7], .03)]
    sc = dict(id=0, name="收放循环", analysisType="Dynamic", enabled=True, gravity=xyz(0, 0, -9810),
              endTime=4.1, stepSize=.01, eventSampleStep=.005, presetMode="AUTO", usePreset=True,
              sequenceEnabled=True, actionSequence=seq, nextActionId=9)
    sensors = [dict(id=7, name="轮轴高度", enabled=True, sensorType="Distance", variable="DeltaPosition",
                    componentMode="Z", pointA=dict(bodyId=0, localPos=xyz(-400, 0, 0)),
                    pointB=dict(bodyId=4, localPos=xyz(298, 0, 0))),
               dict(id=8, name="锁销位移", enabled=True, sensorType="Distance", variable="DeltaPosition",
                    componentMode="Y", pointA=dict(bodyId=0, localPos=xyz(-280, 97, 0)),
                    pointB=dict(bodyId=1, localPos=xyz()))]
    data = dict(formatVersion=read("sequence.motion.json")["formatVersion"], entityIdWatermarks={},
                motionData=dict(bodies=b, joints=j, drives=d, sensors=sensors, scenarios=[sc]))
    register("landing-gear", "19  双轮起落架收放", "驱动与时序", "到位确认、双门联锁和局部计时",
             "打开动作时序。检查双门的时间基准和支柱的前置动作，保存并求解。在实际记录里双击事件定位到位帧，导出事件。"
             "将右门动作时长改为 0.52 s 再求解，比较支柱启动时刻。",
             "原始设置下，锁销退回 65 mm，左、右门到位后延时 0.02 s 放下支柱，放下到位后等待 0.45 s 再收回。"
             "双门关闭后锁定。只延长右门用时，支柱的放下应顺延 0.10 s。", "13.7", data)

    a = Assembly()
    # 纵向框梁的孔、加强缘与端框。舱门位于框梁外侧下缘。
    for side, sgn, bid in [("左", -1, 2), ("右", 1, 3)]:
        sy = -272 if sgn < 0 else 256
        web = box((-133, sy, -232), (1180, 16, 424))
        for k in range(6):
            x = 264 + k*132
            for z in (-97, 60):
                web = cut(web, cyl((x, sy-1, z), Y, 52, 18))
        web = cut(web, cyl((0, sy-1, 0), Y, 37, 18))
        a.part(0, side+"纵梁", web, SLATE)
        for z in [-232, 192]:
            a.part(0, side+"缘条", box((-133, sy-10, z-12 if z<0 else z), (1180, 36, 12)), STEEL)
        a.part(0, side+"主轴座", tube((0, 214*sgn, 0), (0, sgn, 0), 32.2, 73, 42), ALLOY)
        a.part(0, side+"主轴端盖", cyl((0, 273*sgn, 0), (0, sgn, 0), 54, 11), STEEL)
        for k in range(6):
            nut = hex_head((42, 284*sgn, 0), (0, sgn, 0), 6, 7)
            a.part(0, f"{side}轴盖螺栓 {k+1}", rotate(nut, (0, 0, 0), Y, k*60), POLISHED)
        # 门板与框梁铰接，内侧薄加强筋留出双轮运动空间。
        a.part(bid, side+"舱门蒙皮", machined((-131, -235 if sgn<0 else 3, -256), (1176, 232, 8), 12), ALLOY)
        for k, x in enumerate([-107, 153, 436, 726, 995], 1):
            a.part(bid, f"{side}门加强肋 {k}", box((x, -222 if sgn<0 else 19, -248), (18, 203, 15)), STEEL)
        for k, x in enumerate([-115, 332, 888], 1):
            a.part(bid, f"{side}门铰链 {k}", tube((x, 246*sgn, -244), X, 7.1, 14, 118), BLUE)
            a.part(0, f"{side}铰链轴 {k}", cyl((x-8, 246*sgn, -244), X, 7, 134), POLISHED)
    for x, label in [(-150, "前"), (1047, "后")]:
        frame = box((x, -272, -244), (17, 544, 448))
        for y in [-126, 126]:
            frame = cut(frame, cyl((x-1, y, -22), X, 98, 19))
        a.part(0, label+"舱框", frame, STEEL)
    # 收上锁孔位于支柱头部，锁舌沿横向抽出。
    boss = fuse(cyl((0, -83, 0), Y, 83, 166), cyl((0, 0, 0), X, 56, 208))
    boss = cut(boss, cyl((0, -84, 0), Y, 32, 168), cyl((120, -75, 0), Y, 14, 150))
    a.part(4, "主支柱上接头", boss, SILVER)
    a.part(4, "耳轴", cyl((0, -273, 0), Y, 32, 546), GUN)
    a.part(0, "收上锁导套", tube((120, 75, 0), Y, 14.2, 30, 181), STEEL)
    a.part(1, "收上锁舌", cyl((120, 7, 0), Y, 13.5, 180), AMBER)
    a.part(4, "缓冲外筒", cyl((208, 0, 0), X, 58, 267), ALLOY)
    a.part(4, "镀铬活塞杆", cyl((475, 0, 0), X, 40, 257), POLISHED)
    a.part(4, "轮叉", fuse(cyl((732, 0, 0), X, 52, 68), tube((800, -61, 0), Y, 19, 52, 122)), SILVER)
    a.part(4, "轮轴", cyl((800, -177, 0), Y, 18.8, 354), GUN)
    for k, (x, inner, outer, width) in enumerate([(212, 58, 66, 24), (420, 58, 66, 16),
                                                  (454, 58, 71, 21), (698, 40, 54, 34)], 1):
        a.part(4, f"缓冲器卡箍 {k}", tube((x, 0, 0), X, inner, outer, width), STEEL)
    for k, (p, q) in enumerate([((433, -11, 70), (550, -11, 152)),
                               ((550, -11, 152), (703, -11, 53))], 1):
        link(a, 4, f"防扭臂 {k}", p, q, Y, 17, 7.4, 22, COPPER)
    for k, (x,z) in enumerate([(433, 70), (550, 152), (703, 53)], 1):
        a.part(4, f"防扭销轴 {k}", cyl((x,-17,z),Y,7,34), STEEL)
    for sgn, label in [(-1, "左"), (1, "右")]:
        add_wheel(a, 4, (800, sgn*131, 0), 195, 122, label+"轮", True)
    a.write("landing-gear.step", ["landing-gear"])


def aero():
    from OCP.Geom import Geom_BezierCurve
    try:
        from OCP.collections import Array1_gp_Pnt as TColgp_Array1OfPnt
    except ImportError:
        from OCP.TColgp import TColgp_Array1OfPnt
    # 台架与试件使用给定质量属性。试验系数用于检查单位、相对速度和力臂，不对应特定机型。
    b = [body(0, "天平台架", (85, 0, -185), 38, (2800000, 650000, 3100000)),
         body(1, "翼段与测量轴", (90, 0, 0), 3.2, (111000, 9100, 119500))]
    j = [joint(0, "迎角转轴", 0, 1, "Revolute", (80, 0, 0), Y)]
    d = [motor(0, "倾角加载", 0, True, "step(t,0.1s,0deg,0.9s,-12deg)")]
    data = [[-20, -.8, .21], [-12, -.44, .1], [-4, .15, .036], [0, .45, .03],
            [4, .65, .04], [8, .79, .071], [12, .9, .11], [16, .93, .18], [24, .68, .34]]
    coeffs = dict(referenceAreaM2=.12, windMS=xyz(40, 0, 0), densityKgM3=1.225, windScale="1", polar=data)
    forces = [dict(id=6, name="翼段气动力", enabled=True, loadType="Aerodynamic", bodyId=1,
                   actionBodyId=1, actionPoint=xyz(50, 0, 0), direction=xyz(0, 0, 1),
                   directionMode="BodyFixed", magnitudeMode="Constant", aerodynamics=coeffs)]
    sensors = [dict(id=idx, name=name, enabled=True, sensorType="Output", sourceType="vectorForces", sourceId=6,
                    variable=field) for idx,(name,field) in enumerate([
                        ("翼段升力","Lift"),("翼段阻力","Drag"),("相对来流动压","DynamicPressure"),
                        ("有效攻角","Incidence"), ("质心俯仰力矩","My")],1)]
    sc = dict(id=0, name="扫攻角", analysisType="Dynamic", enabled=True, gravity=xyz(), endTime=1.0,
              stepSize=.005, presetMode="AUTO", usePreset=True)
    doc = dict(formatVersion=1, motionData=dict(bodies=b, joints=j, drives=d, sensors=sensors,
                                                vectorForces=forces, scenarios=[sc]), entityIdWatermarks={},
               measurementView=dict(viewportLabels=True,forceScale=1.25,
                                    watched=["vectorForces/6/Lift/0","vectorForces/6/Drag/0"]))
    csv = "攻角[deg],CL,CD\n"+"".join(",".join(map(str, line))+"\n" for line in data)
    (ROOT/"section-polar.csv").write_text(csv,encoding="utf-8-sig",newline="\n")
    register("aero-panel", "20  翼段测力台", "气动力", "相对来流、升阻力与力矩",
             "展开气动力右侧菜单，编辑翼段气动力，检查攻角系数表。保持 40 m/s 求解，在结果中同时显示升力和阻力。把全局来流 X 减半，比较首帧读数。",
             "静止首帧动压 980 Pa，升力 52.92 N，阻力 3.528 N，升力对质心的力矩为 2116.8 N·mm。风速减半后，三项载荷均为原值的四分之一。"
             "系数为教学数据，不用于机型性能预测。","10.6",doc,["section-polar.csv"])

    a = Assembly()
    def curve(points):
        poles=TColgp_Array1OfPnt(1,len(points))
        for i,p in enumerate(points,1):
            poles.SetValue(i,gp_Pnt(*p))
        return BRepBuilderAPI_MakeEdge(Geom_BezierCurve(poles)).Edge()

    def section(y, width):
        # 翼型为两条连续的曲线，封闭细后缘。
        wire=BRepBuilderAPI_MakeWire()
        wire.Add(curve([(0,y,0),(0,y,23),(76,y,30),(170,y,4),(200,y,1)]))
        wire.Add(BRepBuilderAPI_MakeEdge(gp_Pnt(200,y,1),gp_Pnt(200,y,-1)).Edge())
        wire.Add(curve([(200,y,-1),(164,y,-2),(50,y,-16),(0,y,-12),(0,y,0)]))
        face=BRepBuilderAPI_MakeFace(wire.Wire()).Face()
        return cut(BRepPrimAPI_MakePrism(face,gp_Vec(0,width,0)).Shape(),cyl((80,y-1,0),Y,6.2,width+2))
    a.part(1,"测力翼段",section(-288,576),ALLOY)
    a.part(1,"支承芯轴",cyl((80,-380,0),Y,6,750),GUN)
    a.part(0,"测力台底座",machined((-45,-388,-232),(280,776,18),30),BASE)
    for side,sgn in [("近端",-1),("远端",1)]:
        u=(0,sgn,0)
        a.part(1,side+"翼尖封头",section(-300 if sgn<0 else 288,12),AMBER)
        a.part(1,side+"轴套",tube((80,301*sgn,0),u,6,11,19),SLATE)
        y=-355 if sgn<0 else 323
        support=prism([(x,y,z) for x,z in [(6,-208),(44,0),(116,0),(154,-208)]],(0,32,0))
        support=fuse(support,cyl((80,y,0),Y,36,32))
        support=cut(support,cyl((80,y-1,0),Y,19,34),
                    cyl((80,y-1,-74),Y,25,34),cyl((80,y-1,-151),Y,35,34))
        a.part(0,side+"支架",support,SLATE)
        a.part(0,side+"法兰",machined((-7,y-21,-214),(175,74,6),9),STEEL)
        a.part(0,side+"轴承",tube((80,y-3,0),Y,6.2,19,38),SILVER)
        for k, (x,v) in enumerate([(9,-12),(151,-12),(9,44),(151,44)],1):
            a.part(0,f"{side}螺栓 {k}",hex_head((x,y+v,-208),Z,6,7),GUN)
    a.part(0,"转角刻度盘",tube((80,-364,0),Y,6.5,49,6),POLISHED)
    for i in range(-6,7):
        mark=box((79.4,-365,38 if i%2==0 else 42),(1.2,1,10 if i%2==0 else 6))
        a.part(0,f"刻度 {i*5}°",rotate(mark,(80,0,0),Y,i*5),GUN)
    a.part(1,"指示针",prism([(76,-368,0),(84,-368,0),(80,-368,46)],(0,3,0)),RED)
    a.part(1,"旋钮",cyl((80,-380,0),Y,14,12),STEEL)
    for i,y in enumerate([-305,305],1):
        a.part(0,f"安装槽 {i}",machined((-30,y-15,-214),(234,30,7),5),STEEL)
    a.write("aero-panel.step",["aero-panel"])


def direction():
    b = [body(0, "双缸导轨架", (0,0,-38), 32, (2.7e5,5.1e5,7.6e5))]
    joints, cylinders, sensors = [], [], []
    a=Assembly()
    base_plate(a,0,-212,-145,212,145,-75,14,17)
    for bid,y,sign,name,col in [(1,-68,1,"正装",BLUE),(2,68,-1,"反装",TEAL)]:
        b.append(body(bid,name+"杆和滑台",(90*sign,y,0),4,(4510,7900,9280)))
        joints.append(joint(bid,name+"滑轨",0,bid,"Translational",(120*sign,y,0),X))
        cylinders.append(dict(id=bid,name=name+"作动缸",enabled=True,mountMode="Joint",targetJointId=bid,
                              extensionDirection="AlongAxis" if sign==1 else "AgainstAxis",
                              stroke=160,initialStroke=80,pistonDiameter=40,rodDiameter=18,deadVolumeA=10000,deadVolumeB=10000,
                              initialPressureA=.7975,initialPressureB=1,viscousFriction=1.25,internalLeakage=.001,
                              ratedFlowLpm=12,ratedPressureDrop=3.5,supplyMode="DirectionalValve",
                              commandExpression="step(t,0s,0,0.03s,0.7)-step(t,0.15s,0,0.19s,1.4)+step(t,0.30s,0,0.33s,0.7)"))
        for i, (key,label) in enumerate([("AxisDisplacement","轴向位移"),("StrokeChange","相对伸出量"),
                                        ("AxisForce","轴向推力"),("AxisVelocity","轴向速度")]):
            sensors.append(dict(id=10*bid+i, name=name+label, enabled=True, sensorType="Output",
                                sourceType="hydraulicCylinders", sourceId=bid, variable=key))
        def part(owner, label, shape, color):
            a.part(owner,name+label,translate(shape if sign>0 else rotate(shape,(0,0,0),Z,180),(0,y,0)),color)
        part(0,"缸体",tube((-115,0,0),X,20,30,165),col)
        part(0,"端盖",tube((50,0,0),X,9,35,9),SILVER)
        part(0,"密封圈",tube((59,0,0),X,9.1,19,6),GUN)
        part(0,"底盖",cyl((-125,0,0),X,35,10),SILVER)
        for k,x in enumerate([-103,38],1):
            part(0,"油口 "+str(k),cyl((x,0,26),Z,9,13),COPPER)
            part(0,"油嘴 "+str(k),hex_head((x,0,39),Z,10,9),STEEL)
            part(0,"接管 "+str(k),tube((x,0,48),Z,5,7,9),ALLOY)
            saddle=cut(machined((x-11,-38,-61),(22,76,56),6),cyl((x-13,0,0),X,30.1,26))
            part(0,"支座 "+str(k),saddle,BASE)
        part(bid,"活塞",cyl((-45,0,0),X,19.95,15),ALLOY)
        part(bid,"活塞杆",cyl((-30,0,0),X,9,135),POLISHED)
        part(bid,"叉头",cut(machined((105,-17,-33),(30,34,48),3),cyl((120,0,-34),Z,8.1,50)),col)
        part(bid,"销轴",cyl((120,0,-33),Z,8,56),AMBER)
        part(bid,"滑块",machined((96,-46,-47),(48,92,14),6),SLATE)
        for k,dy in enumerate([-36,36],1):
            part(0,"滑轨 "+str(k),box((58,dy-6,-61),(134,12,14)),SILVER)
            for i,u in enumerate([104,136],1):
                part(bid,f"紧固螺钉 {k}-{i}",hex_head((u,dy,-33),Z,4,5),GUN)
        for k, (dy,z) in enumerate([(-23,23),(23,23),(-23,-23),(23,-23)],1):
            part(0,f"贯穿拉杆 {k}",cyl((-126,dy,z),X,2.8,189),STEEL)
            part(0,f"拉杆螺帽 {k}",hex_head((59,dy,z),X,4.4,4.5),ALLOY)
    oil=read("actuator-feedback.motion.json")["motionData"]["hydraulicFluid"].copy()
    oil["supplyPressure"]=5
    cfg=dict(id=0,name="双缸往复",analysisType="Dynamic",enabled=True,gravity=xyz(),endTime=.36,stepSize=.001,
             hydraulicSteadyInit=False,usePreset=True,presetMode="AUTO")
    doc=dict(formatVersion=1,entityIdWatermarks={},motionData=dict(bodies=b,joints=joints,hydraulicCylinders=cylinders,
              hydraulicFluid=oil,sensors=sensors,scenarios=[cfg]),measurementView=dict(viewportLabels=True,
              watched=["hydraulicCylinders/1/AxisDisplacement/0","hydraulicCylinders/2/AxisDisplacement/0"]))
    params=[dict(name=name,unit=u,defaultValue=num,currentValue=num,targetBinding=f"hydraulicCylinders:1:{key}")
            for name,key,u,num in [("缸径","pistonDiameter","m","0.040"),("A 腔初压","initialPressureA","bar","7.975"),
                ("额定流量","ratedFlowLpm","m³/s","0.0002"),("黏性摩擦","viscousFriction","N·s/m","1250"),
                ("杆径","rodDiameter","cm","1.8"),("初始行程","initialStroke","mm","80")]]
    doc["motionData"]["electroImports"]=[dict(id=1,name="正装缸参数换算",enabled=True,modelKind="Mechatronics",platform="参数表",
          oneDimPackage=dict(modelName="正装缸参数换算",fmiVersion="JSON",parameters=params,autoSyncToSolver=False))]
    register("cylinder-direction","21  双缸正反安装","机电液","伸缩方向与副轴位移",
             "展开两个作动缸的安装连接，比较伸出方向。两个滑轨的正轴一致。求解后同时查看两缸的相对伸出量和沿副轴位移。打开正装缸参数换算，检查米、巴和流量换算。",
             "同一阀控输入，正反安装的两缸先伸出再回缩，相对伸出量相等，沿副轴位移、速度、推力符号相反。","12.7",doc)
    a.write("cylinder-direction.step",["cylinder-direction"])


def coupler_path(r, h, path_steps=200):
    # With two skew ground axes (Z,Y), closure fixes sin(phi) without time integration.
    # The pin on the coupler stays normal to the crank's vertical trunnion.
    b0 = arr((r,0,0))
    u0 = unit(arr((180-r,40,h)))
    pin = unit(arr((-40,125,0)))
    cosine = np.dot(u0,pin)
    def frame(u, p):
        return np.column_stack([u,unit(np.cross(p,u)),unit(np.cross(u,np.cross(p,u)))])
    f0 = frame(u0,pin)
    local = f0.T @ (arr((110,-8,67))-b0)
    points = []
    for i in range(path_steps+1):
        t = i/path_steps
        angle = math.radians(65)*t*t*(3-2*t)
        b = r*arr((math.cos(angle),math.sin(angle),0))
        sine = r*(180*(math.cos(angle)-1)+40*math.sin(angle))/((180-b[0])*h)
        if abs(sine) >= 1:
            raise ValueError("输入行程超过闭环工作区")
        c = arr((180+h*sine,40,h*math.sqrt(1-sine*sine)))
        u = unit(c-b)
        j = unit(arr((u[0],u[1],0)))
        a = cosine/np.linalg.norm(u[:2])
        p = a*j+math.sqrt(1-a*a)*np.cross(Z,j)
        pos = b + frame(u,p) @ local
        points.append(dict(progress=t,position=xyz(*pos)))
    return points


def fourbar():
    # Four links including ground. Axes at A and D neither intersect nor run parallel.
    b = (55,0,0)
    c = (180,40,60)
    d = (180,40,0)
    p = (110,-8,67)
    feed = unit(arr(c)-b)
    pin = unit(arr((-40,125,0)))
    sc = read("spatial-rod.motion.json")["motionData"]["scenarios"][0].copy()
    sc.update(name="空间摇臂传动", stepSize=.002, endTime=.4)
    bodies = [
        body(0,"双轴承座与机架",(85,20,-25),18,(98000,170000,221000)),
        body(1,"可调曲柄",(27,0,-16),.94,(314,734,830)),
        body(2,"十字头连杆",(117,20,32),.74,(640,1540,1460)),
        body(3,"输出摇臂",(180,55,30),1.08,(720,880,430))]
    joints = [
        joint(0,"A 主轴",0,1,"Revolute",(0,0,0),Z),
        dict(joint(1,"B 十字轴",1,2,"Universal",b,Z),
             actionPin=xyz(*pin),basePin=xyz(*Z),baseSpin=xyz(*X),actionSpin=xyz(*feed)),
        joint(2,"C 球头",3,2,"Spherical",c,feed),
        joint(3,"D 摇臂轴",0,3,"Revolute",d,Y)]
    drives = [motor(0,"主轴转角",0,expr="step(t,0[s],0[deg],0.4[s],65[deg])")]
    markers = [dict(id=1,name="P 触球中心",enabled=True,bodyId=2,localPosition=xyz(*p),localRotation=dict(w=1,x=0,y=0,z=0))]
    sensors = [dict(id=1,name="摇臂转角",enabled=True,sensorType="JointReaction",variable="JointCoordinate",targetJointId=3)]
    target = coupler_path(48,72)
    csv = "spatial-fourbar-target.csv"
    (ROOT/csv).write_text("progress,x,y,z\n"+"".join(
         f"{s['progress']:.9g},"+",".join(f"{v:.12g}" for v in s['position'].values())+"\n" for s in target),
         encoding="utf-8")
    settings = dict(algorithm="NelderMead",scenarioId=0,objectiveIndex=4,maxIterations=32,functionTolerance=.00001,
                    enableActuatorCapability=False,enableTransmissionCheck=True,
                    couplerJointAId=1,sharedJointBId=2,followerPivotJointO4Id=3,
                    minAllowedTransmissionDeg=45,minAllowedSingularValue=.12,weightTransmission=0,
                    enableTrajectoryFit=True,targetMarkerId=1,maxAllowedPosRmseMm=.50,
                    targetTrajectory=target,matchByProgress=True,sensorId=1,boundSensor=True,sensorMin=-45,sensorMax=10)
    variables = [dict(collection="joints",enabled=True,id=i,entityId=i,name=label,fieldPath="origin."+axis,
                      lowerBound=low,upperBound=high,unit="mm",initialValue=initial) for i,label,axis,low,high,initial in
                 [(1,"曲柄半径","x",42,62,55),(2,"摇臂孔距","z",52,80,60)]]
    data = dict(formatVersion=1,motionData=dict(bodies=bodies,joints=joints,drives=drives,sensors=sensors,markers=markers,
             scenarios=[sc],designOptimization=dict(config=settings,variables=variables)))
    register("spatial-fourbar","22  异面双轴空间四杆","设计与寻优","三维轨迹拟合、两处孔距及传动角",
         "打开设计分析 → 寻优结果，对照曲柄半径、摇臂孔距及触球轨迹。保持轨迹误差上限 0.5 mm，重新寻优，核对传动角。写回最优参数，再撤销写回。原始目标点见随附表。",
         "主轴绕 Z 轴转动，摇臂绕 Y 轴摆动。两杆之间有十字轴和球头。201 个位置的触球轨迹均方根误差不大于 0.5 mm，最小传动角不小于 45°。",
         "15.7",data,[csv])
    a = Assembly()
    base_plate(a,0,-48,-59,233,114,-43,13,9)
    a.part(0,"主动轴承座",cyl((0,0,-43),Z,30,19),STEEL)
    a.part(0,"主轴",cyl((0,0,-24),Z,8,20),SILVER)
    a.part(1,"主轴锁紧圈",tube((0,0,-10),Z,8.1,13,3),AMBER)
    a.part(1,"主轴端盖",hex_head((0,0,-4),Z,10,6),GUN)
    crank = fuse(box((0,-11,-24),(63,22,14)),cyl((0,0,-24),Z,17,14),cyl((63,0,-24),Z,11,14))
    slot = fuse(box((41,-5,-25),(22,10,16)),cyl((41,0,-25),Z,5,16),cyl((63,0,-25),Z,5,16))
    a.part(1,"径向长槽曲柄",cut(crank,slot,cyl((0,0,-25),Z,8,16)),BLUE)
    a.part(1,"长槽垫圈",tube((55,0,-10),Z,4.2,8,2),STEEL)
    a.part(1,"十字轴 竖销",cyl((55,0,-29),Z,4,38),POLISHED)
    a.part(1,"长槽锁紧螺母",hex_head((55,0,-34),Z,8,5),GUN)
    a.part(2,"十字轴芯",tube((55,0,-7.5),Z,4.1,8,15),AMBER)
    a.part(2,"十字轴 横销",bar(b-16*pin,b+16*pin,3.8),POLISHED)
    for sign, label in ((-1,"外"),(1,"内")):
        pt = arr(b)+sign*11.8*pin
        # 两片叉耳均由带孔轴套和折弯接板组成。避免斜圆柱恰好在端面相切，保证 STEP 重读后仍为闭合实体。
        normal=unit(np.cross(feed,pin))
        web=[(4.6,9.55),(9.6,9.55),(19.3,.10),(21,.10),(21,3.22),(11.6,14.05),(4.6,14.05)]
        blade=prism([arr(b)+feed*s+pin*(sign*d)-normal*2.42 for s,d in web],normal*4.84)
        eye=fuse(cyl(pt-pin*2.6,pin,6.3,5.2),blade)
        a.part(2,label+"侧叉耳",cut(eye,cyl(pt-pin*4,pin,4,8)),SLATE)
    a.part(2,"调节杆",bar(arr(b)+feed*21,arr(b)+feed*101,4.2),SILVER)
    a.part(2,"推杆套筒",tube(arr(c)-feed*98,feed,4.3,6.6,88),TEAL)
    a.part(2,"套筒锁紧螺母",hex_head(arr(c)-feed*103,feed,8.4,5),STEEL)
    a.part(2,"连杆球窝",cut(sphere(c,11),sphere(c,8),cyl(c,Y,6,16)),AMBER)
    mid = arr(b)+feed*73
    a.part(2,"测杆夹环",tube(mid-feed*5,feed,6.7,10,10),GUN)
    probe=unit(arr(p)-mid)
    a.part(2,"测杆外筒",tube(mid+probe*8,probe,2.55,4,18),STEEL)
    a.part(2,"触球测杆",bar(arr(p)-probe*32,arr(p)-probe*5.1,2.5),SILVER)
    a.part(2,"测量触球",sphere(p,5.7),RED)
    for i,y in enumerate([21,84],1):
        stand = fuse(box((164,y,-43),(32,12,43)),cyl((180,y,0),Y,16,12))
        a.part(0,"摇臂支座 "+str(i),cut(stand,cyl((180,y-1,0),Y,10,14)),STEEL)
        a.part(0,"轴瓦 "+str(i),tube((180,y,0),Y,8,10,12),COPPER)
    a.part(3,"摇臂轴",cyl((180,16,0),Y,8,84),POLISHED)
    a.part(3,"轴端锁紧盖",hex_head((180,10,0),Y,11,6),GUN)
    rocker=fuse(box((169,57,0),(22,13,80)),cyl((180,57,0),Y,16,13),cyl((180,57,80),Y,11,13))
    adjust=fuse(box((175,56,52),(10,15,28)),cyl((180,56,52),Y,5,15),cyl((180,56,80),Y,5,15))
    a.part(3,"摇臂长槽",cut(rocker,adjust,cyl((180,56,0),Y,8,15)),BLUE)
    a.part(3,"摇臂球头",sphere(c,7.9),POLISHED)
    a.part(3,"球头螺杆",cyl(c,Y,4.5,35),SILVER)
    a.part(3,"球头压板",tube((180,54,60),Y,4.6,9,3),STEEL)
    a.part(3,"螺杆压紧螺母",hex_head((180,70,60),Y,8,6),GUN)
    a.write("spatial-fourbar.step",["spatial-fourbar"])
    # A telescoping probe keeps the marker at P, independent of the gap adjustment.
    fraction = 73. / np.linalg.norm(arr(c)-b)
    start=linked(b,(1,b,1))
    end=linked(c,(2,c,1))
    clamp=linked(mid,(1,b,1-fraction),(2,c,fraction))
    touch=linked(p)
    adjustable("spatial-fourbar",a,[
        (["长槽垫圈","十字轴 竖销","长槽锁紧螺母","十字轴芯","十字轴 横销"],start,None),
        (["外侧叉耳","内侧叉耳","调节杆"],start,end),
        (["推杆套筒","套筒锁紧螺母"],end,start),
        (["连杆球窝","摇臂球头","球头螺杆","球头压板","螺杆压紧螺母"],end,None),
        (["测杆夹环"],clamp,end),
        (["测杆外筒"],clamp,touch),
        (["触球测杆"],touch,clamp)])


def rolling():
    """定高滚过倾斜的试验段。CAD 与轮胎使用同一网格，横坡为 1.25%。"""
    import hashlib
    name = "rolling-road"
    x0 = -1035
    center = (x0, 0, 315)
    def z_of(x, y):
        t = min(1., max(0., (abs(x)-90)/600.))
        return round(8*(1+math.cos(math.pi*t))+.0125*y, 8)
    xs = list(range(-1500, 1501, 30))
    ys = list(range(-300, 301, 100))
    samples = [[x, y, z_of(x, y)] for y in ys for x in xs]
    raw = ("x_mm,y_mm,z_mm\r\n"+"".join(f"{x},{y},{z:.8f}\r\n" for x,y,z in samples)).encode("ascii")
    file = name+"-grid.csv"
    (ROOT/file).write_bytes(raw)
    # 滚动角使用承载平段的有效半径，过起伏时允许产生真实纵向滑移。
    d = read("wheel-100.motion.json")
    d.pop("geometryExchange",None)
    tire, road = d["pluginExtensions"]["vehicle"]["entities"]
    tire.update(name="定高滚动试验胎", subType="Combined", primaryBodyId=2, hardpointOrigin=xyz(*center))
    tire["params"].update(verticalStiffnessNmm=150,verticalDampingNsmm=0,longitudinalStiffN=30000,
                          corneringStiffNRad=62000,camberStiffNRad=6000,trailMm=25,
                          rollingResistance=.012,overturningNmmRad=40000,torsionNmmRad=120000,patchRadiusMm=50)
    road.update(name="起伏段 16 mm", subType="Grid", externalFilePath=file,
                params=dict(frictionMu=.85, samples=samples, longitudinalAxis=list(X),sourceSha256=hashlib.sha256(raw).hexdigest()))
    cfg = d["motionData"]["scenarios"][0]
    cfg.update(name="轮心定高通过起伏段",endTime=1.2,stepSize=.002,linearizedSubsteps=1)
    d["motionData"] = dict(bodies=[
        body(0,"道基与导轨",(0,0,0),540,(12e6,410e6,410e6)),
        body(1,"牵引滑台",(x0,389,218),68,(1.3e6,2e6,1.7e6)),
        body(2,"滚动轮组",center,39,(1.4e6,2.3e6,1.4e6))], joints=[
        joint(0,"纵向进给",0,1,"Translational",(x0,446,125),X),
        joint(1,"轮轴",1,2,"Revolute",center,Y)],drives=[
        motor(0,"滑台进给",0,False,"step(t,0.06[s],0[mm],1.14[s],2070[mm])"),
        motor(1,"车轮滚转",1,True,"step(t,0.06[s],0[rad],1.14[s],6.571428571428571[rad])")],
        sensors=[dict(enabled=True,id=20+i,name=title,sensorType="Output",sourceType="tires",sourceId=1,variable=key)
                 for i,(title,key) in enumerate([("法向力","Fz"),("纵向力","Fx"),("侧向力","Fy"),("压缩量","Deflection"),
                                                ("接地点高程","PointZ"),("切向力","Friction"),("回正力矩","Mz")])],scenarios=[cfg])
    d["measurementView"]=dict(viewportLabels=True,forceScale=.099,
                               watched=["tires/1/Fz/0","tires/1/Fx/0","tires/1/Fy/0"])
    register(name,"23  轮胎通过起伏道面","车辆","定高滚动与横坡",
             "选择起伏段，检查三维高程和纵向剖面。求解后对照 0、0.6 和 1.2 s 的载荷，导出接地系三向力与道面采样点。",
             "起止各停留 0.06 s，轮心沿 X 前进 2070 mm，定高通过 16 mm 起伏。法向力从约 1500 N 增至 3900 N 再回落。横坡 1.25%，接地轴随道面转动。",
             "15.9",d,[file])
    directory=read("练习目录.json")
    next(item for item in directory if item["model"]==name+".motion.json")["page"]="车辆"
    save("练习目录.json",directory)

    a=Assembly()
    add_wheel(a,2,center,325,215,"滚动轮")
    a.part(2,"胎侧相位标记",bar((x0,-110,564),(x0,-110,585),5.5),AMBER)
    # 试验道面和涂线使用同一组分段高程。斜拉伸保持各截面的横坡，支持逐点校核。
    def track(y, width, dz, height):
        line=[(x, y, z_of(x,y)+dz) for x in xs]
        section=[p for i,p in enumerate(line) if i==0 or i+1==len(xs) or
                 abs(line[i+1][2]+line[i-1][2]-2*p[2])>1.e-8]
        return prism(section+[(x,y,z-height) for x,y,z in section[::-1]],(0,width,width*.0125))
    def bed():
        section=[(x, -300, z_of(x,-300)) for x in xs if x in (-1500,1500) or 90<=abs(x)<=690]
        return prism(section+[(1500,-300,-57),(-1500,-300,-57)],(0,600,7.5))
    a.part(0,"道面模块",bed(),(108,119,124))
    for i,y in enumerate([-268,250],1):
        a.part(0,f"边线 {i}",track(y,18,.45,.45),(232,228,203))
    a.part(0,"试验道基",machined((-1540,-375,-145),(3080,954,86),33),BASE)
    a.part(0,"调坡垫板",prism([(-1500,-300,-59),(-1500,300,-59),(-1500,300,-49.5),(-1500,-300,-57)],(3000,0,0)),SLATE)
    # 后侧双轨供轮轴滑台定位，前侧以刻度标明通过里程。
    a.part(0,"牵引基座",machined((-1480,311,-59),(2960,245,121),22),STEEL)
    for j,y in enumerate([363,503],1):
        a.part(0,f"纵向线轨 {j}",box((-1410,y-18,62),(2820,36,36)),POLISHED)
        for i,offset in enumerate((-119,119),1):
            a.part(1,f"滑块 {j}-{i}",box((x0+offset-40,y-31,98),(80,62,37)),GUN)
    a.part(1,"移动托板",machined((x0-189,312,135),(378,244,41),22),BLUE)
    a.part(1,"轴承支座",machined((x0-105,325,176),(210,214,139),12),SLATE)
    a.part(1,"支座轴承",tube((x0,298,315),Y,39,86,252),STEEL)
    a.part(1,"止动环",tube((x0,273,315),Y,39,62,25),AMBER)
    a.part(1,"轮轴测力段",cyl((x0,112,315),Y,39,446),SILVER)
    a.part(1,"轮轴连接段",cyl((x0,-77.4,315),Y,32.5,189.4),STEEL)
    a.part(1,"锁紧端盖",cyl((x0,558,315),Y,58,22),SLATE)
    for i,sign in enumerate([-1,1],1):
        a.part(0,f"限位挡块 {i}",machined((sign*1360-25,315,99),(50,234,98),10),RED)
        for j,sy in enumerate([-1,1],1):
            a.part(0,f"端部螺栓 {i}-{j}",hex_head((sign*1360,432+sy*76,197),Z,17,13),SILVER)
    for j,x in enumerate(range(-1400,1401,100),1):
        mark=38 if x%500==0 else 20
        a.part(0,f"百毫米刻度 {j}",box((x-3,-358,-59),(6,mark,1)),AMBER if mark>30 else ALLOY)
    a.write(name+".step",[name])


def main():
    cases = {"rolling": rolling, "fourbar": fourbar, "direction": direction, "aero": aero, "landing": landing, "spatial": spatial, "actuators": actuators, "specimens": specimens, "instruments": instruments, "wheel": wheel}
    ap = argparse.ArgumentParser()
    ap.add_argument("cases", nargs="*", choices=list(cases)+["all"], default=["all"])
    selection = ap.parse_args().cases
    for name in (cases if "all" in selection else selection):
        cases[name]()


if __name__ == "__main__":
    main()
