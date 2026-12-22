"""回读主版航空后台试验导出的文件。只使用标准库，数值来自导出文件本身。

python tools/trial_engine_checks/check_aircraft_outputs.py <试验输出目录>
"""
import csv
import math
import sys
from pathlib import Path


def close(actual, expected, tolerance):
    if not math.isclose(actual, expected, rel_tol=0.0, abs_tol=tolerance):
        raise ValueError(f"{actual} 与 {expected} 相差超过 {tolerance}")


def read(folder, name, count, time=None, stopped=False):
    with (folder / (name + ".csv")).open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != count:
        raise ValueError((name, "数据行数", len(rows), count))
    for row in rows:
        if None in row or None in row.values() or "" in row.values():
            raise ValueError((name, "缺列或多列"))
        if name != "mount":
            status = row["计算状态"]
            if stopped and not status.startswith("中止") or not stopped and status != "完成":
                raise ValueError((name, status))
    if time and not all(float(x[time]) < float(y[time]) for x, y in zip(rows, rows[1:])):
        raise ValueError((name, "时间列不递增"))
    return rows


def integral(rows, value, coordinate):
    return 0.5 * math.fsum((float(a[value]) + float(b[value])) *
                           (float(b[coordinate]) - float(a[coordinate])) for a, b in zip(rows, rows[1:]))


def verify(folder):
    time = "时间 (s)"
    station = "站轮载 (N)"
    static = read(folder, "case-01", 3)
    close(sum(float(s[station]) for s in static), (14000 + 510) * 9.80665, 1e-6)
    for row in static:
        close(float(row["单轮载荷 (N)"]) * int(row["轮数"]), float(row[station]), 1e-6)
    tire = read(folder, "case-02", 201)
    for row in tire:
        resultant = math.hypot(float(row["纵向力 (N)"]), float(row["侧向力 (N)"]))
        close(resultant, float(row["切向合力 (N)"]), 1e-6)
        if resultant > 0.75 * float(row["法向力 (N)"]) + 1e-6:
            raise ValueError("单轮超出摩擦界限")

    for name, speed, sampled, stroke in (("case-03", 2., 104901.557, 283.564),
                                         ("drop", 2.25, 115729.129, 292.351)):
        rows = read(folder, name, 2001, time)
        close(float(rows[0]["下沉速度 (m/s)"]), speed, 1e-8)
        close(max(float(r[station]) for r in rows), sampled, 0.1)
        close(max(float(r["行程 (mm)"]) for r in rows), stroke, 0.001)
        for row in rows:
            close(sum(float(row[k+"力 (N)"]) for k in ("气体", "液压", "摩擦", "止挡")),
                  float(row["支柱力 (N)"]), 1e-5)
        impulse = integral(rows, station, time)
        work = integral(rows, "支柱力 (N)", "行程 (mm)") / 1000.
        # 采样表的积分与积分器内步累计量允许存在离散化误差。
        close(impulse, float(rows[-1]["轮载冲量 (N·s)"]), abs(impulse) * 0.005)
        close(work, float(rows[-1]["支柱净功 (J)"]), abs(work) * 0.01)
        print(f"{name} 采样冲量 {impulse:.6f} N·s，示功图积分 {work:.6f} J")
    landing = read(folder, "case-04", 2001, time)
    contacts = [next(float(row[time]) for row in landing if float(row[key+station]) > 1)
                for key in ("左主", "右主", "前轮")]
    if not (contacts[0] < contacts[1] < contacts[2]):
        raise ValueError(contacts)
    taxi = read(folder, "case-05", 3501, time)
    for key, expected in [("前向位置 (m)", 47.961), ("横向位置 (m)", 4.106), ("前进速度 (m/s)", 11.999)]:
        close(float(taxi[-1][key]), expected, .001)
    scan = read(folder, "case-06", 169, "滑行速度 (m/s)")
    critical = next(row for row in scan if float(row["滑行速度 (m/s)"]) == 17)
    close(float(critical["最大实部 (1/s)"]), 1.2128845, 1e-5)
    close(float(critical["振荡频率 (Hz)"]), 7.331, .001)

    clock = "全局时间 (s)"
    door = "舱门开度 (°)"
    for name, count, final, phase in (("case-07", 11328, 5.6635, "收起支柱"),
                                      ("case-08", 11328, 5.6635, "放下支柱"),
                                      ("case-09", 8264, 4.131382, "重力放下")):
        rows = read(folder, name, count, clock)
        trigger = next(row for row in rows if row["当前动作"] == phase)
        if float(trigger[door]) < 70 or float(trigger["动作时间 (s)"]) > 0.001:
            raise ValueError((name, trigger))
        close(float(rows[-1][clock]), final, 0.001)
        for key, expected in [("上位锁闭合", name == "case-07"), ("下位锁闭合", name != "case-07")]:
            close(float(rows[-1][key]), int(expected), 1e-7)
    for name, initial in (("case-10", 0), ("doors-reverse", 80)):
        rows = read(folder, name, 7001, clock)
        close(float(rows[-1][clock]), 3.5, .001)
        for row in (rows[0], rows[-1]):
            close(float(row[door]), initial, 1e-7)
        close(float(rows[3400][door]), 80 - initial, 1e-7)
    for name, count, end in (("case-11", 5601, 2.8), ("timeout", 12601, 6.3)):
        rows = read(folder, name, count, clock, stopped=True)
        close(float(rows[-1][clock]), end, .001)
        for row in rows:
            close(float(row["放下角 (°)"]), 0, 1e-8)
            close(float(row["下位锁闭合"]), 0, 1e-8)
    mounted = read(folder, "mount", 351, "time_s")
    close(float(mounted[0]["axial_N"]), 2197.35, 1e-5)
    close(float(mounted[0]["absolute_MPa"]), 1.2, 1e-6)
    close(next(float(x["time_s"]) for x in mounted if float(x["normal_N"]) > 1), .011, 1e-7)
    for key, value, t in [("normal_N", 16857.812, .064), ("stroke_mm", 225.924, .211)]:
        peak = max(mounted, key=lambda row: float(row[key]))
        close(float(peak[key]), value, .001)
        close(float(peak["time_s"]), t, 1e-6)
        print(f"{key} 峰值 {peak[key]}，时刻 {peak['time_s']} s")
    for name, title in (("drop", "计算完成"), ("timeout", "计算中止")):
        html = (folder / (name + ".html")).read_text(encoding="utf-8-sig")
        if not all(x in html for x in (title, "主要结果", "试验条件", "data:image/")) or "\ufffd" in html:
            raise ValueError((name, "报告状态、条件、内嵌图表或编码不符"))
    print("通过 11 个方案、改参落震、反向舱门、延时故障、三维机构、完成与中止报告")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
