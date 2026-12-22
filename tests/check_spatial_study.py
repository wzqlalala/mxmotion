"""Recompute R-U-S-R trials from exported values, with no solver, Qt or CAD dependencies."""
from pathlib import Path
from math import sin, cos, sqrt, radians, dist, hypot
import argparse
import csv


def unit(v):
    return tuple(x / hypot(*v) for x in v)


def cross(u, v):
    return tuple(u[i-2]*v[i-1] - u[i-1]*v[i-2] for i in range(3))


def dot(u, v):
    return sum(x*y for x, y in zip(u, v))


def minus(u, v):
    return tuple(x-y for x, y in zip(u, v))


def center(r, length, progress):
    # |BC| constant, rotation of OC about Y, and both trunnions perpendicular.
    angle = radians(65)*progress**2 * (3-2*progress)
    b = r*cos(angle), r*sin(angle), 0
    c0 = 180., 40., length
    b0 = r, 0., 0.
    s = (dist(c0, b0)**2 - (180-b[0])**2 - (40-b[1])**2 - length**2)/(2*length*(180-b[0]))
    c = 180+length*s, 40., length*sqrt(1-s*s)
    d0, d = unit(minus(c0, b0)), unit(minus(c, b))
    n0 = unit((-40, 125, 0))
    a = dot(d0, n0)/hypot(*d[:2])
    dx, dy = unit(d[:2])
    n = a*dx - sqrt(1-a*a)*dy, a*dy + sqrt(1-a*a)*dx, 0.

    def triad(axis, normal):
        w = unit(cross(axis, normal))
        return axis, cross(w, axis), w

    v0 = minus((110., -8., 67.), b0)
    coeffs = [dot(v0, u) for u in triad(d0, n0)]
    return [base+dot(col, coeffs) for base, col in zip(b, zip(*triad(d, n)))]


def verify(folder):
    with (folder/"spatial-fourbar-study.csv").open(encoding="utf-8-sig", newline="") as src:
        rows = list(csv.reader(src))

    def line(name):
        return next(i for i, row in enumerate(rows) if row and row[0] == name)

    decision = rows[line("轨迹均方根误差")]
    trials = rows[line("序号")+1:line("迭代")-1]
    history = rows[line("迭代")+1:line("原方案时间 [s]")-1]
    assert int(history[-1][1]) == len(trials) == int(trials[-1][0])
    assert all(int(a[1]) < int(b[1]) for a,b in zip(history,history[1:]))
    assert abs(float(history[-1][2])-float(decision[3])) < 1e-12
    assert abs(float(history[-1][4])-float(decision[3])) < 1e-12
    assert abs(float(history[-1][3])-float(rows[line("最小传动角")][3])) < 1e-10
    for i, (lo,hi) in enumerate([(42.,62.),(52.,80.)]):
        bins = sorted(int(12*(float(r[5+i])-lo)/(hi-lo)) for r in trials[3:15])
        assert bins == list(range(12)), bins
    print(f"分层初值 12 组，每列各层只出现一次。末轮记录与第 {len(trials)} 次评估后的候选一致。")
    for col, label in [(2, "原方案"), (3, "候选方案")]:
        i = line(label+"进度")
        radius, length = (float(rows[line(title)][col]) for title in ("曲柄半径", "摇臂孔距"))
        squares = []
        closure = 0.
        for k in range(201):
            progress, t, x, y, z, a, b, c, deviation = map(float, rows[i+1+k])
            assert abs(progress-k/200.) < 1.e-12 and abs(t-.4*progress) < 1.e-11
            measured = x, y, z
            goal = a, b, c
            assert dist(goal, center(48., 72., progress)) < 1.e-9
            closure = max(closure, dist(measured, center(radius, length, progress)))
            assert abs(dist(goal, measured)-deviation) < 1.e-9
            squares.append(dist(goal, measured)**2)
        rmse = sqrt(sum(squares)/len(squares))
        assert abs(rmse-float(decision[col])) < 1.e-10
        assert closure < 0.0002, closure
        print(f"{label} 201 帧  参数 {radius:.9g}, {length:.9g} mm  重算均方根误差 {rmse:.12g} mm  "
              f"与独立闭环解最大偏差 {closure:.9g} mm")
    assert float(decision[3]) < .5 < float(decision[2])
    assert float(rows[line("最小传动角")][3]) >= 45
    assert float(rows[line("测量最小值")][3]) >= -45
    assert float(rows[line("测量最大值")][3]) <= 10


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    verify(parser.parse_args().folder)
