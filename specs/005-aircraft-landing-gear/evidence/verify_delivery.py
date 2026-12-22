"""直接读取随包参数和采样，核对 03 两种下沉速度、06 扫速及 12 气室压力。

使用 uv run verify_delivery.py <航空试验与三维落震压缩包>。不加载工作台或求解器。
"""
# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "scipy"]
# ///
import csv
import io
import json
import math
import sys
import zipfile
from types import SimpleNamespace

import numpy as np
from scipy.integrate import solve_ivp
from scipy.interpolate import Akima1DInterpolator, CubicHermiteSpline
from scipy.optimize import brentq, minimize_scalar
from scipy.signal import find_peaks


def file(z, group, prefix, ext):
    path, = (p for p in z.namelist()
             if p.split("/")[-2].startswith(group) and p.split("/")[-1].startswith(prefix)
             and p.endswith(ext))
    return z.read(path).decode("utf-8-sig")


def rows(z, group, prefix):
    return list(csv.DictReader(io.StringIO(file(z, group, prefix, ".csv"))))


def profile(z, group, prefix):
    return SimpleNamespace(**json.loads(file(z, group, prefix, ".aircraft.json"))["parameters"])


def smooth(u):
    if u <= 0:
        return 0.
    if u >= 1:
        return 1.
    return u * u * (3 - 2 * u)


def positive(x):
    return 0 if x <= 0 else x - 0.00005 if x >= 0.0001 else 5000 * x * x


def pressure(p, x, rate):
    gamma = 1 + (p.fastExponent - 1) * smooth(abs(rate) / p.transition_m_s)
    volume = p.gasVolume_m3 - x * p.piston_m2
    return p.precharge_Pa * (p.gasVolume_m3 / volume)**gamma


def drop(p, export):
    # 本对照只用于包内这两次垂向冲击。直接积分簧上、簧下质量的绝对坐标。
    assert p.spinRatio == p.brake_Nm == p.liftRatio == p.autoCharge == p.roadType == 0
    M = p.dropMass_kg
    m = p.mainCount * p.wheelMass_kg
    area = p.piston_m2
    left = np.linspace(0., p.maxStroke_m, 5)
    holes = [p.hole0_m2, p.hole25_m2, p.hole50_m2, p.hole75_m2, p.hole100_m2]
    slopes = Akima1DInterpolator(left, holes).derivative()(left)
    slopes[0] = slopes[-1] = 0
    metering = CubicHermiteSpline(left, holes, slopes)

    def normal(z, speed):
        if z <= 0:
            return 0.
        elastic = p.tireK_N_m * z
        viscous = p.tireC_Ns_m * speed * smooth(z / .003)
        return p.mainCount * (elastic + (viscous if viscous >= 0 else elastic * math.tanh(viscous/elastic)))

    def axial(x, v, shear):
        gas = (pressure(p, x, v) - 101325.) * area
        cd = p.cdOut + (p.cdIn - p.cdOut) * smooth(.5 + v / .02)
        ratio = area / (cd * float(metering(max(0., min(x, p.maxStroke_m)))))
        oil = .5 * p.oil_kg_m3 * area * ratio**2 * v * math.hypot(v, 1e-5)
        bearing = p.bearingMu * abs(shear) * (1 + 2 * p.overhang_m / p.bearingGap_m)
        seal = p.sealMu * max(0., gas) * (1 + .3 * math.exp(-(v / .05)**2))
        drag = (bearing + seal) * math.tanh(v / .012)
        ext, comp = -x, x - p.maxStroke_m
        end = p.stop_N_m * (positive(comp) - positive(ext))
        viscous = p.stop_Ns_m * (smooth(comp*1000) * positive(v) - smooth(ext*1000) * positive(-v))
        return gas + end + drag + oil + viscous, (drag + oil + viscous) * v

    def rhs(t, y):
        top, vd, wheel, vw, omega, lag, impulse, work, loss = y
        n = normal(wheel, vw)
        shear = p.mu * n * math.tanh(p.longGrip * lag / p.mu)
        gate = smooth(wheel / .0001)
        dl = (p.radius_m * omega - p.speed_m_s - math.hypot(p.speed_m_s, .25) * lag) / p.longRelax_m
        load, diss = axial(top - wheel, vd - vw, shear)
        return (vd, 9.80665 - load / M, vw, 9.80665 + (load - n) / m,
                -p.radius_m * shear / (p.mainCount * p.wheelI_kg_m2),
                gate * dl - (1. - gate) * 100. * lag, n, load * (vd - vw), diss)

    zero = brentq(lambda x: axial(x, 0., 0.)[0], -.05, 0.)
    y0 = (zero, p.sink_m_s, 0., p.sink_m_s, 0., 0., 0., 0., 0.)
    sol = solve_ivp(rhs, (0., p.duration_s), y0, method="DOP853", dense_output=True,
                    rtol=2e-10, atol=1e-12, max_step=.002)
    assert sol.success
    ts = np.array([float(line["时间 (s)"]) for line in export])
    ys = sol.sol(ts)
    reference = np.array([normal(a, b) for a, b in zip(*ys[2:4])])
    actual = np.array([float(line["总轮载 (N)"]) for line in export])
    err = np.max(np.abs(actual - reference))
    xerr = np.max(np.abs(ys[0] - ys[2] - np.array([float(line["行程 (mm)"]) for line in export]) * .001))
    assert err / max(reference) < .002 and xerr < 1e-4, (err, xerr)
    peaks, _ = find_peaks(reference, distance=55, prominence=1000)
    assert len(peaks) >= 2
    def minus_load(t):
        return -normal(*sol.sol(t)[2:4])
    impact = []
    for k in peaks[:2]:
        optimum = minimize_scalar(minus_load, bounds=(ts[k-1], ts[k+1]), method="bounded",
                                  options={"xatol": 1e-10})
        impact.append((-optimum.fun, optimum.x))
    highest, peak_t = max(impact)
    assert abs(ts[np.argmax(actual)] - peak_t) < .001
    assert abs(max(actual) / highest - 1) < .002
    print(f"{p.sink_m_s:.2f} m/s  " + "  ".join(f"{f:.5f} N @ {t:.8f} s" for f, t in impact))
    print(f"最大逐点轮载偏差 {err:.7g} N，最大行程偏差 {1000*xerr:.7g} mm")
    for num, key in enumerate(["轮载冲量 (N·s)", "支柱净功 (J)", "阻尼摩擦耗能 (J)"], 6):
        rel = abs(float(export[-1][key]) / ys[num, -1] - 1)
        print(f"{key} 相对偏差 {rel:.6g}")
        assert rel < .005


def shimmy(p, data):
    # 对全部速度点独立计算状态矩阵的谱。表中给出振荡对频率与所有根的最大实部。
    I, d, length = p.torsionI_kg_m2, p.trail_m, p.sideRelax_m
    error = []
    for r in data:
        speed = float(r["滑行速度 (m/s)"])
        roots = np.linalg.eigvals([[0, 1, 0],
                                   [-p.torsionK_Nm_rad / I, -p.torsionC_Nms_rad / I,
                                    -d * p.cornering_N_rad / (I * length)],
                                   [speed, d, -speed / length]])
        error.append([abs(max(roots.real) - float(r["最大实部 (1/s)"])),
                      abs(max(roots.imag) / (2 * np.pi) - float(r["振荡频率 (Hz)"]))])
    assert len(error) == 169 and np.max(error) < 1e-7
    print(f"摆振 {len(error)} 点，增长率与频率最大绝对误差", np.max(error, axis=0))


def mounted(z):
    obj = json.loads(file(z, "01", "12 ", ".motion.json"))
    p = SimpleNamespace(**obj["aircraftStruts"][0]["settings"]["parameters"])
    data = rows(z, "02", "12 ")
    s = np.array([float(row["stroke_mm"]) / 1000 for row in data])
    t = np.array([float(row["time_s"]) for row in data])
    p_abs = np.array([float(row["absolute_MPa"]) * 1e6 for row in data])
    # 仅有行程采样时，先用指数的两端严格包络。再检查峰速区的绝热关系。
    slow = np.array([pressure(p, x, 0.) for x in s])
    fast = np.array([pressure(p, x, p.transition_m_s) for x in s])
    assert len(data) == 351 and np.all(p_abs <= np.maximum(slow, fast) + 1.e-5)
    assert np.all(p_abs >= np.minimum(slow, fast) - 1.e-5)
    mask = abs(np.gradient(s, t)) > 1.2 * p.transition_m_s
    assert sum(mask) > 50
    fast_err = np.max(abs(p_abs[mask] / fast[mask] - 1))
    assert fast_err < 1.e-6, fast_err
    initial = (p_abs[0] - 101325) * p.piston_m2
    assert abs(initial - float(data[0]["axial_N"])) < .01
    print(f"台架压力 {len(data)} 帧，{sum(mask)} 个高速采样点，最大相对偏差 {fast_err:.5g}，首帧 {initial:.2f} N")


if __name__ == "__main__":
    with zipfile.ZipFile(sys.argv[1]) as archive:
        drop(profile(archive, "01", "03 "), rows(archive, "02", "03 "))
        drop(profile(archive, "03", "03 "), rows(archive, "03", "03 "))
        shimmy(profile(archive, "01", "06 "), rows(archive, "02", "06 "))
        mounted(archive)
