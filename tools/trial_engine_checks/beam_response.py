"""从导出的固定界面四面体模型独立检验基座激励、四阶响应及节点等效应力。"""
from pathlib import Path
import argparse
import numpy as np
from pyNastran.bdf.bdf import BDF
from scipy.linalg import eigh


def assemble(folder):
    model = BDF(debug=False, log=None)
    model.read_bdf(str(folder / "beam-modes.bdf"), validate=True, xref=True)
    case = model.subcases[1]
    method = model.methods[case.get_parameter("METHOD")[0]]
    spcs = model.get_reduced_spcs(case.get_parameter("SPC")[0])
    nodes = sorted(model.nodes)
    if len(nodes) != 28 or method.nd != 4 or len(model.elements) != 36:
        raise ValueError("该测试仅适用于试用练习中的 28 节点固定界面梁")
    index = {node: i for i, node in enumerate(nodes)}
    fixed = {index[n] for s in spcs for n in s.node_ids if s.components == "123"}
    if fixed != set(range(4)):
        raise ValueError("本例固定界面应为首个截面的 4 个节点")
    size = 3 * len(nodes)
    stiffness = np.zeros((size, size))
    mass = np.zeros(size)
    tensor = np.zeros((len(nodes), 6, size))
    volume = np.zeros(len(nodes))
    for element in model.elements.values():
        ids = np.array([index[n] for n in element.node_ids])
        xyz = np.array([model.nodes[n].get_position() for n in element.node_ids])
        mat = model.materials[element.Mid()]
        young, nu, rho = mat.E(), mat.Nu(), mat.Rho()
        mu = young / (2 * (1 + nu))
        lam = 2 * mu * nu / (1 - 2 * nu)
        elasticity = np.diag([2 * mu] * 3 + [mu] * 3)
        elasticity[:3, :3] += lam
        jac = np.column_stack((np.ones(4), xyz))
        vol = np.linalg.det(jac) / 6.
        if vol <= 0.:
            raise ValueError("四面体体积无效")
        gradients = np.linalg.inv(jac)[1:].T
        strain = np.zeros((6, size))
        for i, (x, y, z) in zip(ids, gradients):
            strain[:, 3*i:3*i+3] = np.array([[x, 0, 0], [0, y, 0], [0, 0, z],
                                               [y, x, 0], [0, z, y], [z, 0, x]])
            mass[3*i:3*i+3] += rho * vol / 4.
        stress = elasticity @ strain
        stiffness += strain.T @ stress * vol
        tensor[ids] += stress * vol
        volume[ids] += vol
    tensor /= volume[:, None, None]
    free = np.array([i for i in range(size) if i // 3 not in fixed])
    eig, phi = eigh(stiffness[np.ix_(free, free)], np.diag(mass[free]), subset_by_index=(0, method.nd-1))
    # BDF 采用吨，求解记录中的广义坐标按 kg 做质量归一化。基座沿全局 Z 轴平移。
    full = np.zeros((size, method.nd))
    full[free] = phi / np.sqrt(1000.)
    gamma = (1000. * mass[2::3]) @ full[2::3]
    return eig, gamma, tensor @ full


def displacement(t):
    s = np.clip(t / .008, 0., 1.)
    return .1 * s * s * (3. - 2. * s)


def velocity(t):
    # MotionFunction::Get_y_dx 的前向差分。
    dt = 1.e-7
    return (displacement(t + dt) - displacement(t)) / dt


def excitation(times, fraction):
    u, v = 0., velocity(0.)
    acceleration, speed = [], []
    for now, then in zip(times[:-1], times[1:]):
        h = then - now
        trial = velocity(now + fraction*h) + (displacement(now) - u) / h
        acceleration.append((trial - v) / h)
        speed.append(trial)
        u += trial * h
        v = trial
        # 线性化欧拉的柔体投影规则。位置投影和速度校正有不同的进入条件。
        residual = displacement(then) - u
        if abs(residual) > 2.e-5:
            if abs(residual) > 5.e-5:
                u += residual
            v = velocity(then)
    return np.array(acceleration), np.array(speed)


def propagate(times, eig, gamma, acceleration, speed, alpha, beta, ratio):
    damping = alpha + beta*eig + 2.*ratio*np.sqrt(eig)
    q = np.zeros((len(times), len(eig)))
    # 瑞利质量项作用于绝对速度，广义载荷含基座速度项。
    for n, load in enumerate(acceleration + alpha*speed):
        h = times[n+1] - times[n]
        previous = q[n-1] if n else q[n]
        q[n+1] = ((2 + h*damping)*q[n] - previous - h*h*gamma*load) / (1 + h*damping + h*h*eig)
    return q


def stress_peak(q, recovery):
    stress = np.einsum("nkc,tc->tnk", recovery, q)
    x, y, z, xy, yz, zx = np.moveaxis(stress, -1, 0)
    vm = np.sqrt(.5*((x-y)**2 + (y-z)**2 + (z-x)**2) + 3*(xy**2 + yz**2 + zx**2))
    i, j = np.unravel_index(np.argmax(vm), vm.shape)
    return vm[i, j], i, j


def check(folder, csv_folder, fraction):
    eig, gamma, recovery = assemble(folder)
    times = np.arange(1601) * .0001
    acc, speed = excitation(times, fraction)
    print("步内采样位置", fraction, "前四步基座等效加速度 (mm/s²)", acc[:4])
    configs = [(0., 0., 0.), (24., 0., 0.), (0., .0004, 0.), (0., 0., .04), (10., .0002, 0.)]
    for i, config in enumerate(configs):
        q = propagate(times, eig, gamma, acc, speed, *config)
        peak, frame, node = stress_peak(q, recovery)
        print(f"beam-{i} 独立节点应力峰值 {peak:.11f} MPa，时刻 {times[frame]:.4f} s，第 {node+1} 节点")
        path = csv_folder / f"beam-{i}.csv"
        if fraction == 0. and i == 4 and not path.is_file():
            continue  # 早期基准仅保存四种阻尼的坐标记录。
        data = np.loadtxt(path, delimiter=",")
        np.testing.assert_allclose(data[:, 0], times, atol=1.e-12, rtol=0.)
        observed = data[:, 1:]
        if observed.shape != q.shape or not np.isfinite(observed).all():
            raise ValueError("需要 1,601 帧的四阶模态坐标")
        # 向量正负号取决于特征求解器。只允许整阶符号翻转，不做幅值或时间校正。
        error = np.minimum(np.linalg.norm(observed-q, axis=0), np.linalg.norm(observed+q, axis=0))
        error /= np.linalg.norm(q, axis=0)
        print("各阶全时程相对 L2 误差", error)
        if error.max() > 1.e-6:
            raise ValueError("离散强迫响应超出误差限")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="run.py 的输出目录")
    parser.add_argument("--step-start", type=Path, help="可选的步首采样对照 CSV 目录")
    args = parser.parse_args()
    check(args.folder, args.folder, .5)
    if args.step_start:
        check(args.folder, args.step_start, 0.)
