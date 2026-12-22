"""复核表格读数、端点、施力矢量和通道标识。可选同一工程的另一组导出独立交叉检查。"""
import argparse
import csv
from math import dist, hypot, isfinite
from pathlib import Path


def data(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        yield from csv.DictReader(file)


def xyz(row, label):
    if label == "F":
        return tuple(float(row[f"F{axis} [N]"]) for axis in "xyz")
    return tuple(float(row[f"{label} {axis} [mm]"]) for axis in "XYZ")


def sample(row, key):
    return float(next(v for k, v in row.items() if k.endswith(f"({key})")))


def pairs(path, count):
    points = list(data(path))
    assert len(points) == count * 2, (path, len(points))
    assert len({p["运行编号"] for p in points}) == 1 and points[0]["运行编号"]
    for i in range(count):
        a, b = points[2*i:2*i+2]
        assert int(a["帧"]) == int(b["帧"]) == i + 1 and a["通道"] != b["通道"]
        assert a["时间 [s]"] == b["时间 [s]"]
        for mark in (a, b):
            assert all(isfinite(x) for x in xyz(mark, "A"))
            if mark["标注类型"] == "力":
                assert not mark["B X [mm]"] and mark["单位"] == "N"
            else:
                assert mark["标注类型"] == "标尺" and not mark["Fx [N]"]
        yield a, b


def check(root, other, out):
    delta = []
    for number, name, count in [("01", "measurement-load", 51), ("08", "guide-pin", 51),
                                ("20", "aero-panel", 201), ("21", "cylinder-direction", 361)]:
        marks = list(pairs(root / f"marks-{number}.csv", count))
        raw = list(data(root / f"{number}.csv"))
        assert len(raw) == count
        ref = {}
        if other and number != "08":
            ref = {(r["帧"], r["通道"]): r for p in pairs(other / f"{name}-annotations.csv", count) for r in p}
        aligned = list(pairs(root / "marks-01-1.csv", count)) if ref and number=="01" else marks
        worst = cross = 0.
        for (a, b), row in zip(marks, raw):
            assert abs(float(a["时间 [s]"])-float(row["时间 [s]"])) < 1.e-10
            if number in ("01", "08"):
                ruler, load = (a, b) if a["标注类型"] == "标尺" else (b, a)
                gap = dist(xyz(ruler, "A"), xyz(ruler, "B"))
                force = 20 * max(0., 100.-gap) if number == "01" else 2 * (10. - gap)
                worst = max(worst, abs(gap-float(ruler["数值"])),
                            abs(force-hypot(*xyz(load, "F"))), abs(force-float(load["数值"])))
            elif number == "20":
                combined = tuple(u+v for u, v in zip(xyz(a,"F"), xyz(b,"F")))
                total = tuple(sample(row, f"vectorForces/6/F{c}/0") for c in "xyz")
                worst = max(worst, dist(combined, total), dist(xyz(a,"A"),xyz(b,"A")),
                            *(abs(hypot(*xyz(x,"F"))-abs(float(x["数值"]))) for x in (a,b)))
            else:
                for x in (a,b):
                    expected = sample(row, x["通道"])
                    origin, end = xyz(x,"A"), xyz(x,"B")
                    worst = max(worst, abs(dist(origin, end)-abs(expected)), abs(end[0]-origin[0]-expected),
                                abs(float(x["数值"])-expected))
            if ref:
                # 01 预设会自动细分为 4 步，作用点随二重积分的离散步长变化。
                # 数值与力按默认结果独立验算，双端坐标只比较同一积分步长。
                for x in aligned[int(a["帧"])-1]:
                    y = ref[x["帧"], x["通道"]]
                    assert (x["单位"], x["标注类型"]) == (y["单位"], y["标注类型"])
                    assert abs(float(x["时间 [s]"])-float(y["时间 [s]"])) < 1.e-10
                    diffs = []
                    for field in ("数值", *list(x)[8:17]):
                        assert bool(x[field]) == bool(y[field])
                        diffs.append(abs(float(x[field])-float(y[field])) if x[field] else 0.)
                    delta.append([number,x["帧"],x["时间 [s]"],x["通道"],*diffs])
                    cross = max(cross, *diffs)
        print(f"{number}  {count*2} 行  物理量最大差 {worst:.9g}   对照最大差 {cross:.9g}" if ref else
              f"{number}  {count*2} 行  物理量最大差 {worst:.9g}")
        assert worst < 1.e-6 and cross < 1.e-6, (number,worst,cross)
    if (root/"01-cm-annotations.csv").exists():
        a,b = list(pairs(root/"01-cm-annotations.csv",51))[-1]
        x = a if a["标注类型"] == "标尺" else b
        assert x["单位"] == "cm" and abs(float(x["数值"])*10.-dist(xyz(x,"A"),xyz(x,"B")))<1.e-9
        selected = list(data(root/"01-selected.csv"))
        assert len(selected)==51 and len(selected[0])==3 and abs(float(list(selected[-1].values())[-1])-9.)<1.e-9
    if out and delta:
        with out.open("w",encoding="utf-8-sig",newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["练习","帧","时间_s","通道","读数绝对差",*[f"{k}{c}_差_mm" for k in "AB" for c in "XYZ"],
                            *[f"F{c}_差_N" for c in "xyz"]])
            writer.writerows(delta)


if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("folder",type=Path)
    parser.add_argument("--reference",type=Path)
    parser.add_argument("--out",type=Path)
    args=parser.parse_args()
    check(args.folder,args.reference,args.out)
