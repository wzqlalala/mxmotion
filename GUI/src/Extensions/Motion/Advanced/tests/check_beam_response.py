"""独立校核练习 10 的四阶模态响应与节点应力。依赖 NumPy。

运行 check_beam_response.py <旧端 --trial-panels 结果目录> [--next <对照目录>]
四面体刚度、集中质量、模态和应力恢复均由原始工程重新组装。
"""

import argparse
import json
from pathlib import Path

import numpy as np


def assemble(flex):
    """组装线弹性四面体。坐标为 mm，质量为 kg，应力为 MPa。"""
    mat = flex["material"]
    young, nu, rho = (mat[k] for k in ("youngModulus", "poissonRatio", "density"))
    xyz = np.array([[p["x"], p["y"], p["z"]] for p in flex["mesh"]["nodes"]], float)
    size = len(xyz)
    mass = np.zeros(size)
    stiffness = np.zeros((3 * size, 3 * size))
    recovery = np.zeros((size, 6, 3 * size))
    hooke = np.eye(6) * young / (2 * (1 + nu))
    hooke[:3, :3] = young * nu / ((1 + nu) * (1 - 2 * nu))
    for i in range(3):
        hooke[i, i] = young * (1 - nu) / ((1 + nu) * (1 - 2 * nu))
    for element in np.array(flex["mesh"]["tetrahedra"]):
        points = np.column_stack([np.ones(4), xyz[element]])
        gradient = np.linalg.inv(points)[1:]
        volume = abs(np.linalg.det(points)) / 6
        b = np.zeros((6, 3 * size))
        for i, node in enumerate(element):
            dx, dy, dz = gradient[:, i]
            b[:, 3 * node:3 * node + 3] = [
                [dx, 0, 0], [0, dy, 0], [0, 0, dz],
                [dy, dx, 0], [0, dz, dy], [dz, 0, dx],
            ]
        mass[element] += rho * volume / 4
        stiffness += 1000 * volume * b.T @ hooke @ b
        recovery[element] += rho * (volume / 4) * hooke @ b
    recovery /= mass[:, None, None]
    free = [i for i in range(3 * size) if i // 3 not in flex["attachGroups"][0]]
    mass_transform = np.eye(3 * size)[:, free] / np.sqrt(np.repeat(mass, 3)[free])
    eig, modes = np.linalg.eigh(mass_transform.T @ stiffness @ mass_transform)
    omega = np.sqrt(eig[:4])
    phi = mass_transform @ modes[:, :4]
    # 令振型在 z 方向的质量参与因子为正，消除不同特征求解器的符号不定性。
    phi *= np.sign(mass @ phi[2::3])
    return omega, mass @ phi[2::3], (recovery @ phi).reshape(-1, 4)


def exact(time, omega, gamma, alpha=10., beta=.0002):
    """求解 q'' + c q' + ω² q = -Γ (u'' + α u')，u 为 0 到 0.1 mm 三次基座位移。"""
    duration = .008
    accel = 6 * .1 / duration**2
    c = alpha + beta * omega**2
    decay = c / 2
    damped = np.sqrt(omega**2 - decay**2)
    # 默认瑞利质量项采用绝对速度。驱动段右端为二次多项式。
    quadratic = accel * gamma * alpha / (duration * omega**2)
    slope = (accel * gamma * (2 / duration - alpha) - 2 * c * quadratic) / omega**2
    const = (-accel * gamma - c * slope - 2 * quadratic) / omega**2

    def driven(t):
        a = -const
        b = (-slope + decay * a) / damped
        h = np.exp(-decay * t) * (a * np.cos(damped * t) + b * np.sin(damped * t))
        v = -decay * h + damped * np.exp(-decay * t) * (-a * np.sin(damped * t) + b * np.cos(damped * t))
        return h + const + slope * t + quadratic * t*t, v + slope + 2 * quadratic * t

    # 驱动结束时保持 q 和 q' 连续，其后求解自由衰减。
    a, v = driven(duration)
    b = (v + decay * a) / damped
    free = np.maximum(time[:, None] - duration, 0.)
    return np.where(time[:, None] <= duration, driven(np.minimum(time[:, None], duration))[0],
                    np.exp(-decay * free) * (a * np.cos(damped * free) + b * np.sin(damped * free)))


def peak(time, q, recovery):
    """按节点汇总各单元的应力张量后再计算 Von Mises 应力。"""
    peaks = []
    for start in range(0, len(time), 4000):
        sig = (q[start:start + 4000] @ recovery.T).reshape(-1, recovery.shape[0] // 6, 6)
        x, y, z, xy, yz, zx = sig.transpose(2, 0, 1)
        vm = np.sqrt(.5 * ((x-y)**2 + (x-z)**2 + (y-z)**2) + 3 * (xy**2 + yz**2 + zx**2))
        i, j = np.unravel_index(vm.argmax(), vm.shape)
        peaks.append((float(vm[i, j]), float(time[start + i]), int(j + 1)))
    return max(peaks)


def trajectory(path):
    data = np.loadtxt(path, delimiter=",")
    if data.shape[1] != 5 or not np.isfinite(data).all():
        raise ValueError(f"{path} 需要时间、四阶模态坐标")
    q = data[:, 1:]
    # 第一个有效驱动增量具有相同方向。统一符号后与参与因子为正的振型相乘。
    q *= -np.sign(q[4])
    return data[:, 0], q


def forcing(path, omega, gamma, recovery):
    """无阻尼隐式欧拉离散方程反推四个模态分别承受的基座加速度。"""
    t, q = trajectory(path)
    h = t[1] - t[0]
    previous = np.vstack([q[0], q[:-2]])
    acc = -((1 + (omega * h)**2) * q[1:] - 2 * q[:-1] + previous) / (h*h * gamma)
    value, when, node = peak(t, q, recovery)
    print(f"{path.name} 无阻尼峰值 {value:.9f} MPa，{when:.7f} s，节点 {node}")
    print("前 4 步等效加速度 (mm/s²)", np.round(acc[:4, 0], 4))
    print("第 3 至 78 步加速度斜率 (mm/s³)", round(np.polyfit(t[3:79], acc[2:78, 0], 1)[0], 3))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("result", type=Path)
    parser.add_argument("--next", type=Path, help="含 beam-0.csv 的对照目录")
    parser.add_argument("--model", type=Path, default=Path(__file__).resolve().parents[6] /
                        "docs/examples/measurement/beam-0.motion.json")
    args = parser.parse_args()
    model = json.loads(args.model.read_text(encoding="utf-8-sig"))["motionData"]
    if model["drives"][0]["expression"] != "step(t,0[s],0[mm],0.008[s],0.1[mm])":
        raise ValueError("本校核只适用于练习 10 原始基座位移")
    omega, gamma, recovery = assemble(model["autoFlexBodies"][0])
    print("固定接口频率 (Hz)", omega / (2 * np.pi))
    grid = np.linspace(0., .16, 160001)
    reference, when, node = peak(grid, exact(grid, omega, gamma), recovery)
    print(f"闭式解峰值 {reference:.10f} MPa，{when:.7f} s，节点 {node}")
    forcing(args.result / "beam-undamped.csv", omega, gamma, recovery)
    if args.next:
        forcing(args.next / "beam-0.csv", omega, gamma, recovery)
    errors = []
    for level in range(6):
        t, q = trajectory(args.result / f"beam-rayleigh-{level}.csv")
        if not np.allclose(np.diff(t), .0001 / (1 << level), atol=1.e-12):
            raise ValueError("采样步长与加密级别不符")
        value, when, node = peak(t, q, recovery)
        errors.append(abs(value / reference - 1))
        print(f"{t[1]*1.e6:7g} μs，{value:.10f} MPa，{when:.8f} s，节点 {node}，峰值误差 {errors[-1]:.4%}")
    if not all(np.diff(errors) < 0) or errors[-1] > .003:
        raise ValueError("步长减半后应力峰值未收敛至闭式解的 0.3% 范围内")


if __name__ == "__main__":
    main()
