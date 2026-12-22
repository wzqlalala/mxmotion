"""复核包络 STL、三角面表与姿态。sealed 或 --sealed 要求闭合二维流形。"""
import argparse
import csv
import json
import struct
from collections import Counter, defaultdict
from math import dist, fsum, hypot, isclose, isfinite
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def minus(a, b):
    return tuple(x - y for x, y in zip(a, b))


def cross(a, b):
    return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])


def area_vector(points):
    a, b, c = points
    return cross(minus(b, a), minus(c, a))


def check_normal(points, normal, source):
    area = area_vector(points)
    length = hypot(*area)
    require(isfinite(length) and length > 0, f"{source} 退化三角形或坐标无效")
    require(dist(normal, tuple(v / length for v in area)) < 1e-7, f"{source} 法向与顶点绕序不符")
    return length / 2


def volume(points, origin):
    # 先平移至局部原点，减小大坐标的消减误差。
    a, b, c = (minus(p, origin) for p in points)
    return sum(x*y for x, y in zip(a, cross(b, c))) / 6


def topology(faces, sealed, defects=None):
    """按 STL 坐标完全相同的点焊接后的索引检查，不靠距离阈值粘合相邻薄壁。"""
    facets = set()
    half = Counter()
    links = defaultdict(list)
    for face in faces:
        key = tuple(sorted(face))
        require(len(set(key)) == 3 and key not in facets, f"退化或重复面 {face}")
        facets.add(key)
        for i, u in enumerate(face):
            v, w = face[i-2], face[i-1]
            half[u, v] += 1
            links[u].append((v, w))
    require(facets, "外表面为空")
    require(all(half[v, u] == n for (u, v), n in half.items()), "存在开边或朝向错误")
    multi = [(u, v) for (u, v), n in half.items() if u < v and n > 1]
    branched = {p for pair in multi for p in pair}
    if defects is not None:
        defects.extend(multi)

    # 每条边恰接两面时，顶点邻接图的度均为 2。须再排除多个不相连的环。
    corners = 0
    for vertex, pairs in links.items():
        if vertex in branched:
            continue  # 已计入多面共边，避免把分叉误报为孤立角接触。
        neighbors = defaultdict(list)
        for u, v in pairs:
            neighbors[u].append(v)
            neighbors[v].append(u)
        pending = [pairs[0][0]]
        while pending:
            pending.extend(neighbors.pop(pending.pop(), ()))
        if neighbors:
            corners += 1
            if defects is not None:
                defects.append((vertex, vertex))
    require(not sealed or not (multi or corners),
            f"封合失败，多面共边 {len(multi)} 条，孤立角接触 {corners} 个")
    return len(multi), corners


def check_surface(stl, stream, sealed, positions=None):
    require(stl.read(80).startswith(b"MxSim.Motion"), "STL 文件头错误")
    count, = struct.unpack("<I", stl.read(4))
    nodes, welded, faces = {}, {}, []
    original, rounded = [], []
    displacement = swept_bound = 0.0
    for i, row in enumerate(csv.DictReader(stream), 1):
        require(i == int(row["triangle_id"]), f"第 {i} 行三角形序号错误")
        tri = tuple(tuple(float(row[k+d+"_mm"]) for d in "xyz") for k in "abc")
        data = struct.unpack("<12fH", stl.read(50))
        binary = (data[3:6], data[6:9], data[9:12])
        current = float(row["volume_mm3"])
        if i == 1:
            expected, origin, binary_origin = current, tri[0], binary[0]
        require(current == expected and 0 < current < float("inf"), f"第 {i} 行体积无效或不一致")
        area = check_normal(tri, tuple(float(row["n"+d]) for d in "xyz"), f"CSV 第 {i} 面")
        check_normal(binary, data[:3], f"STL 第 {i} 面")
        delta = max(dist(a, b) for a, b in zip(tri, binary))
        displacement = max(displacement, delta)
        # 顶点线性移动到舍入坐标时，两条边向量的变化量至多各为 2δ。
        # 展开叉积得到运动中的面积上界，再乘 δ 限制这片面扫过的体积。
        a, b, c = tri
        swept_bound += delta * (area + delta * (dist(a, b) + dist(a, c) + 2*delta))
        face = []
        for k, point, actual in zip("abc", tri, binary):
            idx = int(row[k+"_id"])
            require(idx > 0 and nodes.setdefault(idx, point) == point, f"点号 {idx} 坐标不一致")
            # 导出器 CSV 保留 17 位有效数字，STL 直接转 float32。这里检查序列化，不设置工程公差。
            require(struct.unpack("<3f", struct.pack("<3f", *point)) == actual,
                    f"第 {i} 面 {k} 点与 STL 单精度坐标不符")
            face.append(welded.setdefault(actual, len(welded)))
        faces.append(tuple(face))
        original.append(volume(tri, origin))
        rounded.append(volume(binary, binary_origin))
    require(count == len(faces) > 0 and not stl.read(1), "STL 与面表数量或长度不符")
    require(len(nodes) == len(welded), "不同点号在 STL 中合并，请检查重复坐标或单精度损失")
    defects = []
    multi, corners = topology(faces, sealed, defects)
    if positions is not None:
        # 从焊接后的实际 STL 恢复端点，避免借用被验程序的接触判定或计数。
        coords = list(welded)
        positions.update(tuple(sorted((coords[u], coords[v]))) for u, v in defects)
    exact, approximate = fsum(original), fsum(rounded)
    require(exact > 0 and isclose(exact, expected, rel_tol=1e-9, abs_tol=1e-6),
            f"CSV 有向体积 {exact} 与记录 {expected} 不符")
    require(approximate > 0 and abs(approximate - exact) <= swept_bound + max(1e-6, exact*1e-9),
            f"STL 有向体积 {approximate} 与 CSV {exact} 超出舍入界限")
    return len(welded), count, multi, corners, exact, approximate, displacement


def check_contacts(stream, expected, info):
    reader = csv.DictReader(stream)
    require({"kind", "axis", "from_x_mm", "to_z_mm", "cell_mm", "reference_id", "run_id"}
            <= set(reader.fieldnames or []), "缺少边角接触表头")
    actual = set()
    for n, row in enumerate(reader, 1):
        require(n == int(row["id"]), "边角接触编号不连续")
        points = [tuple(float(row[f"{pos}_{axis}_mm"]) for axis in "xyz") for pos in ("from", "to")]
        require(all(isfinite(x) for p in points for x in p), f"接触 {n} 坐标无效")
        cell = float(row["cell_mm"])
        require(cell > 0 and cell == info.get("cell_mm", cell), f"接触 {n} 网格边长不符")
        require(row["run_id"] == info.get("runId", row["run_id"]) and
                int(row["reference_id"]) == info.get("referenceBodyId", int(row["reference_id"])),
                f"接触 {n} 工况或参考系错误")
        delta = minus(points[1], points[0])
        if row["kind"] == "corner":
            require(not row["axis"] and points[0] == points[1], f"角接触 {n} 端点应重合")
        else:
            require(row["kind"] == "edge" and row["axis"] in ("X", "Y", "Z"), f"接触 {n} 类型或轴无效")
            require(all(isclose(v, cell if d == row["axis"] else 0., rel_tol=2e-8, abs_tol=1e-10)
                        for d, v in zip("XYZ", delta)), f"共边 {n} 方向或长度错误")
        pair = tuple(sorted(struct.unpack("<3f", struct.pack("<3f", *p)) for p in points))
        require(pair not in actual, f"重复的接触 {n}")
        actual.add(pair)
    require(actual == expected, f"接触位置不符，漏报 {len(expected-actual)}，多报 {len(actual-expected)}")


def check_poses(stream):
    times = {}
    count = 0
    for count, row in enumerate(csv.DictReader(stream), 1):
        bid, t = int(row["body_id"]), float(row["time_s"])
        require(isfinite(t) and times.get(bid, -float("inf")) < t, f"第 {count} 行姿态时间无效")
        times[bid] = t
        lo, hi = int(row["from_frame"]), int(row["to_frame"])
        require(1 <= lo <= hi and int(row["interpolated"]) == int(lo != hi), f"第 {count} 行帧范围错误")
        require(abs(sum(float(row["q"+k])**2 for k in "wxyz") - 1) < 1e-8, f"第 {count} 行四元数无效")
    require(count, "姿态表为空")
    return count, len(times)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", default=Path(".local/checks-ui41"))
    parser.add_argument("stem", nargs="?", default="envelope")
    parser.add_argument("--sealed", action="store_true", help="要求无多面共边、无孤立角接触")
    parser.add_argument("--contacts", action="store_true", help="要求边角接触表的位置与 STL 一致")
    args = parser.parse_args()
    p, stem = args.directory, args.stem
    info_path = p / (stem + "-info.json")
    info = json.loads(info_path.read_text(encoding="utf-8-sig")) if info_path.exists() else {}
    sealed = args.sealed or stem == "sealed" or info.get("filledCells", 0) > 0
    with (p / (stem + ".stl")).open("rb") as stl, (p / (stem + "-surface.csv")).open(
            encoding="utf-8-sig", newline="") as stream:
        positions = set()
        points, count, multi, corners, exact, rounded, delta = check_surface(stl, stream, sealed, positions)
    contacts = p / (stem + "-contacts.csv")
    if args.contacts or contacts.is_file():
        with contacts.open(encoding="utf-8-sig", newline="") as stream:
            check_contacts(stream, positions, info)
        print(f"边角接触表与 STL 匹配，已核对 {len(positions)} 处坐标")
    for name, measured in (("edgeContacts", multi), ("cornerContacts", corners)):
        require(name not in info or info[name] == measured, f"{name} 记录与 STL 实测 {measured} 不符")
    with (p / (stem + "-poses.csv")).open(encoding="utf-8-sig", newline="") as stream:
        poses, bodies = check_poses(stream)
    print(f"{stem} {'封合' if sealed else '普通'} 外表面 {points} 点 {count} 片，开边数 0，"
          f"多面共边数 {multi}，孤立角接触数 {corners}，CSV 有向体积 {exact:.12g} mm³，"
          f"STL 有向体积 {rounded:.12g} mm³，最大点舍入位移 {delta:.6g} mm，"
          f"{poses} 个姿态，{bodies} 个运动体")


if __name__ == "__main__":
    main()
