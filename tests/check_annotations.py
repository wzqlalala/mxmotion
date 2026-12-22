"""Check engineering-unit annotation exports independently of Qt and the renderer."""
import csv
import math
import sys
from pathlib import Path

folder = Path(sys.argv[1]) if len(sys.argv)>1 else Path("build-next/measurement_out")


def rows(stem):
    with (folder / (stem + ".csv")).open(encoding="utf-8-sig", newline="") as sf:
        return list(csv.DictReader(sf))


def group(stem, count):
    data = rows(stem + "-annotations")
    assert len(data) == 2 * count, (stem, len(data))
    assert len({x["运行编号"] for x in data}) == 1
    for frame in range(count):
        a, b = data[frame*2:frame*2+2]
        assert int(a["帧"]) == int(b["帧"]) == frame+1
        assert a["时间 [s]"] == b["时间 [s]"]
        assert a["通道"] != b["通道"]
        yield float(a["时间 [s]"]), a, b


def point(row, name):
    return tuple(float(row[f"{name} {k} [mm]"]) for k in "XYZ")


def force(row):
    assert row["标注类型"] == "力" and row["单位"] == "N", row
    assert not row["B X [mm]"]
    return tuple(float(row[f"F{k} [N]"]) for k in "xyz")


def distance(row):
    assert row["标注类型"] == "标尺" and row["单位"] == "mm"
    assert not row["Fx [N]"]
    return math.dist(point(row,"A"), point(row,"B"))


worst = 0.
actual = rows("aero-panel")
assert len(actual) == 201
for (time, a, b), raw in zip(group("aero-panel",201), actual):
    assert abs(time - float(raw["t[s]"])) < 1e-11
    assert math.dist(point(a,"A"),point(b,"A")) < 1e-8
    total = tuple(x+y for x,y in zip(force(a),force(b)))
    worst = max(worst, math.dist(total, (float(raw["Fx[N]"]), 0., float(raw["Fz[N]"]))))
    for item in [a,b]:
        worst = max(worst, abs(math.hypot(*force(item))-abs(float(item["数值"]))))
assert worst < 1e-7, worst
print(f"wing panel: 402 rows, maximum force discrepancy {worst:.10g} N")

worst = 0.
actual = rows("cylinder-direction")
assert len(actual) == 361
for (time, a, b), raw in zip(group("cylinder-direction",361), actual):
    assert abs(time - float(raw["t[s]"])) < 1e-11
    for item in [a,b]:
        i = int(item["通道"].split("/")[1])
        dx = point(item,"B")[0] - point(item,"A")[0]
        expected = float(raw[f"axis{i}[mm]"])
        worst = max(worst, abs(dx-expected), abs(distance(item)-abs(expected)), abs(float(item["数值"])-expected))
assert worst < 1e-7, worst
print(f"actuators: 722 rows, maximum signed displacement discrepancy {worst:.10g} mm")

worst = 0.
for time, a, b in group("measurement-load",51):
    ruler, load = (a,b) if a["标注类型"] == "标尺" else (b,a)
    dx = distance(ruler)
    assert abs(float(ruler["数值"])-dx) < 1e-8
    expected = 20 * max(0., 100.-dx)
    worst = max(worst, abs(float(load["数值"])-expected), abs(math.hypot(*force(load))-expected))
assert abs(expected-200) < 1e-6
assert worst < 1e-6, worst
print(f"custom load: 102 rows, maximum discrepancy against measured endpoints {worst:.10g} N")
