"""核查练习 39 至 43 的原生导出。可读完整通道 ZIP 或两次工作台导出目录。"""
from __future__ import annotations

import argparse
import csv
import io
import math
from pathlib import Path
import zipfile


STEMS = ("press-rf", "press-ff", "press-ff-stiff", "cable-leaf", "cable-leaf-distributed")
POINT_FIELDS = ("ContactPoint", "ContactNormal", "ContactDisplacementA", "ContactDisplacementB", "SlipSpeed")


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def check_file(file, number):
    rows = csv.reader(file)
    header = next(rows)
    require(header[:2] == ["帧", "时间 [s]"], header[:2])
    keys = {s.rsplit("(", 1)[-1].rstrip(")"): i for i, s in enumerate(header[2:], 2)}
    wire = number >= 42
    prefix = "flexibleCables/0/CableContact" if wire else "contacts/1/"
    names = [k for k in keys if k.startswith(prefix)]
    require(len({k.split("/")[2] for k in names}) == (6 if wire else 14), f"{number} 通道数量")
    locations = [keys[k] for k in names if k.split("/")[2] in POINT_FIELDS]
    require(len(locations) == (0 if wire else 17), f"{number} 作用位置通道")
    normal = keys[prefix + ("Normal/0" if wire else "NormalForce/0")]
    depth = keys[prefix + ("Depth/0" if wire else "Penetration/0")]
    count = keys[prefix + ("Count/0" if wire else "ActivePoints/0")]
    force = prefix + ("Force/" if wire else "ContactForce/")
    require("[N]" in header[normal] and "[mm]" in header[depth], f"{number} 单位")
    loads, depths = [], []
    active = []
    for i, row in enumerate(rows):
        loc = f"练习 {number} 第 {i + 1} 帧"
        require(len(row) == len(header) and int(row[0]) == i + 1, loc + " 列或帧号")
        require(abs(float(row[1]) - .0001 * i) < 1.e-11, loc + " 时间")
        f, d, points = float(row[normal]), float(row[depth]), float(row[count])
        require(all(math.isfinite(v) and v >= 0 for v in (f, d, points)), loc + " 非负有限值")
        require(points.is_integer() and (f > 0) == (d > 0) == (points > 0), loc + " 接触状态")
        if f > 1.e-9:
            active.append(i)
        loads.append(f)
        depths.append(d)

        def value(name):
            x = float(row[keys[name]])
            require(math.isfinite(x), loc + " " + name)
            return x

        z = value("bodies/2/Displacement/2")
        if i < 100 or i >= 2410:
            require(abs(z) < 1.e-4, loc + " 初始或返回位置")
        if 710 <= i < 1790:
            require(abs(z + .5) < 1.e-4, loc + " 保持位置")
        if not wire:
            require(all(bool(row[j]) == bool(points) for j in locations), loc + " 有效位置")
            require(points <= 1 and abs(f - 20 * d) < 1.e-9, loc + " 单点刚度")
            require(abs(value(prefix + "ContactElasticEnergy/0") - .0005 * f * d) < 1.e-9, loc + " 弹性势能")
            if points:
                require(all(math.isfinite(float(row[j])) for j in locations), loc + " 作用点非有限")
                for axis in "012":
                    n = value(prefix + "ContactNormal/" + axis)
                    require(abs(value(force + axis) - f * n) < 1.e-9, loc + " 作用力方向")
                tip_z = 4.2 + z + value(prefix + "ContactDisplacementA/2")
                mid_z = tip_z + .5 * d * value(prefix + "ContactNormal/2")
                require(abs(mid_z - value(prefix + "ContactPoint/2")) < 1.e-4, loc + " 作用点高度")
        elif number == 42:
            require(points <= 1 and abs(f - 10 * d) < 1.e-9, loc + " 节点刚度")
        if not points:
            require(all(value(force + axis) == 0 for axis in "012"), loc + " 分离后的合力")
        if i == 1700:
            fz = value(force + "2")
            root = value("joints/1/ReactionForce/2")
            support = value("drives/1/ReactionForce/2") + value("joints/2/ReactionForce/2")
            require(max(abs(fz + root), abs(fz - support)) < 1.e-4, loc + " 载荷平衡")
            if wire:
                require(5.8 < value("cableNodes/0/NodeZ/4") < 5.95, loc + " 跨中高度")
                require(points == (1 if number == 42 else 22), loc + " 有效点数")
    require(len(loads) == 2801, f"{number} 帧数错误")
    require(len(active) > 1200 and active[0] > 350 and active[-1] < 2150, f"{number} 受力时间窗")
    impulse = .00005 * math.fsum(x + y for x, y in zip(loads, loads[1:]))
    return loads, depths, impulse


def compare(get_file):
    hold = []
    for number, stem in enumerate(STEMS, 39):
        with get_file(0, number, stem) as a, get_file(1, number, stem) as b:
            left, ld, li = check_file(a, number)
            right, rd, ri = check_file(b, number)
        hold.append(left[1700])
        force = max(abs(x - y) for x, y in zip(left, right))
        depth = max(abs(x - y) for x, y in zip(ld, rd))
        require(force < 1.e-4 and depth < 1.e-4 and abs(li - ri) < .005 * li, f"{number} 两版差异")
        print(f"{number}  0.17 s  {left[1700]:.9f} / {right[1700]:.9f} N  "
              f"最大差 {force:.4g} N、{depth:.4g} mm  冲量 {li:.9g} / {ri:.9g} N·s")
    require(hold[1] < hold[2] < hold[0], "上片刚度与保持段法向力的关系")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="完整通道原始导出.zip 或主版输出目录")
    parser.add_argument("next_dir", type=Path, nargs="?", help="使用输出目录时，填写 Next 输出目录")
    args = parser.parse_args()
    if args.next_dir is not None:
        def native(side, number, stem):
            path = args.next_dir / (stem + ".csv") if side else args.source / f"{number}.csv"
            return path.open("r", encoding="utf-8-sig", newline="")

        compare(native)
    else:
        with zipfile.ZipFile(args.source) as z:
            def packed(side, number, stem):
                prefix = ("Next/" if side else "主版/") + str(number) + " "
                name, = [k for k in z.namelist() if k.startswith(prefix) and k.endswith(".csv")]
                return io.TextIOWrapper(z.open(name), encoding="utf-8-sig", newline="")

            compare(packed)


if __name__ == "__main__":
    main()
