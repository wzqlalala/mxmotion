"""独立读回单材料四面体固定接口验算件，使用行和集中质量，与桌面模态检查逐阶对照。

在引擎或桌面板回归完成后执行
uv run --no-project --python 3.12 --with pyNastran==1.4.1 --with "scipy<1.16" python tools/check_flex_deck.py .local/engine-check
仅测试需要这些包，交付程序无需 Python。
"""
import csv
import math
from pathlib import Path

import numpy as np
from scipy.linalg import eigh
from pyNastran.bdf.bdf import BDF


def check_frequency_card(rows: list[list[str]], modes: int, low: float | None, high: float | None) -> None:
    """固定接口导出器只写阶数和可选的截断频率。空字段与显式的零频率不能混用。"""
    if len(rows) != 1 or not rows[0] or modes is None or modes < 1 or rows[0][0] != str(modes):
        raise ValueError("两种计算文件的模态阶数不同")
    row = rows[0]
    if low is not None or (len(row) > 1 and row[1]):
        raise ValueError("此校核件不应指定频率下限")
    if high is None:
        if len(row) != 1:
            raise ValueError("仅 INP 指定了截断频率")
        return
    if len(row) != 3 or not row[2]:
        raise ValueError("INP 缺少截断频率或含多余字段")
    cutoff = float(row[2])
    if not (math.isfinite(high) and high > 0 and math.isclose(cutoff, high, rel_tol=1e-9)):
        raise ValueError("两种计算文件的截断频率不同或无效")


def check_inp_equivalence(path: Path, model: BDF, fixed_nodes: set[int], method) -> None:
    """按单材料悬臂试件的实际计算卡核对两份输入，不依赖导出器的注释或读回逻辑。"""
    cards = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        line = line.strip().upper().replace(" ", "")
        if not line or line.startswith("**"):
            continue
        if line.startswith("*"):
            if line in cards:
                raise ValueError(f"该单段校核件不应有重复关键字 {line}")
            values = cards[line] = []
        else:
            values.append(line.split(","))
    if not {"*MATERIAL,NAME=MAT1", "*SOLIDSECTION,ELSET=STRUCTURE,MATERIAL=MAT1", "*STEP", "*ENDSTEP"} <= cards.keys():
        raise ValueError("实体材料、截面或分析步定义不完整")
    check_frequency_card(cards.get("*FREQUENCY", []), method.nd, method.v1, method.v2)
    if cards.get("*NODEFILE") != [["U"]]:
        raise ValueError("两种计算文件的节点位移输出请求不同")
    mat = model.materials[1]
    e, nu = cards["*ELASTIC"][0]
    rho = cards["*DENSITY"][0][0]
    np.testing.assert_allclose([float(e), float(nu), float(rho)], [mat.E(), mat.Nu(), mat.Rho()], rtol=1e-9)
    nodes = cards["*NODE,NSET=ALLNODES"]
    cells = cards["*ELEMENT,TYPE=C3D4,ELSET=STRUCTURE"]
    if len(nodes) != len(model.nodes) or {int(row[0]) for row in nodes} != set(model.nodes):
        raise ValueError("节点编号或数量不同")
    for nid, x, y, z in nodes:
        np.testing.assert_allclose([float(x), float(y), float(z)], model.nodes[int(nid)].get_position(), atol=1e-10)
    if len(cells) != len(model.elements) or {int(row[0]) for row in cells} != set(model.elements):
        raise ValueError("单元编号或数量不同")
    for eid, *connection in cells:
        if list(map(int, connection)) != model.elements[int(eid)].node_ids:
            raise ValueError(f"单元 {eid} 连接关系不同")
    ports = set()
    for key, card in cards.items():
        if key.startswith("*NSET,NSET=PORT_"):
            number = int(key.split("_")[-1])
            group = {int(n) for line in card for n in line if n}
            if not group or group != set(model.sets[1000 + number].ids):
                raise ValueError(f"接口组 {number} 的定义在两种文件中不一致")
            ports.update(group)
    constraints = {(int(n), int(lo), int(hi), float(v)) for n, lo, hi, v in cards["*BOUNDARY"]}
    if ports != fixed_nodes or constraints != {(n, 1, 3, 0.) for n in fixed_nodes}:
        raise ValueError("固定接口或约束自由度不同")
    print("INP and BDF match for mesh, material, boundary, interface, mode count and cutoff [Hz]", method.v2)


def check_sleeve_interfaces(folder: Path, model: BDF) -> None:
    """两道节点环，第二道同时对应两个独立转动副。所有文件按实际节点号核对。"""
    with (folder / "sleeves-board.csv").open(encoding="utf-8-sig", newline="") as src:
        rows = list(csv.DictReader(src))
    groups = {1: set(), 2: set()}
    for row in rows:
        group, node = int(row["port_id"]), int(row["node_id"])
        if row["joint_ids"] != {1: "0", 2: "1 2"}[group]:
            raise ValueError("节点表与运动副不一致")
        groups[group].add(node)
        if any(row["fixed_" + x] != "1" for x in "xyz"):
            raise ValueError("节点表漏固定自由度")
        np.testing.assert_allclose([float(row[x + "_mm"]) for x in "xyz"], model.nodes[node].get_position(),
                                   rtol=1e-9, atol=1e-10)
    if len(rows) != 32 or len(groups[1] | groups[2]) != 32:
        raise ValueError("接口环有重复节点或漏导")
    for i, nodes in groups.items():
        if len(nodes) != 16 or nodes != set(model.sets[1000+i].ids):
            raise ValueError(f"节点表接口 {i} 的节点号和计算文件不一致")


def check_mode_table(folder, model, nodes, free, mass, modes, k, m, name):
    """独立核对同频重根的整个子空间。单看某一对振型会受到特征向量任意旋转的影响。"""
    with (folder / name).open(encoding="utf-8-sig", newline="") as src:
        rows = list(csv.DictReader(src))
    if len(rows) != len(nodes) * modes:
        raise ValueError("振型导出行数异常")
    frequencies = []
    normalized = []
    for mode in range(1, modes + 1):
        chosen = [row for row in rows if int(row["mode"]) == mode]
        if [int(row["node_index_0"]) for row in chosen] != list(range(len(nodes))):
            raise ValueError("振型导出顺序或编号异常")
        freq, = {float(row["frequency_hz"]) for row in chosen}
        frequencies.append(freq)
        coords = [[float(row[c+"_mm"]) for c in "xyz"] for row in chosen]
        np.testing.assert_allclose(coords, [model.nodes[n].get_position() for n in nodes], atol=1e-8)
        raw = np.array([[float(row[f"phi_{c}_raw"]) for c in "xyz"] for row in chosen])
        unit = np.array([[float(row[f"phi_{c}_normalized"]) for c in "xyz"] for row in chosen])
        np.testing.assert_allclose(raw / np.linalg.norm(raw, axis=1).max(), unit, atol=1e-12)
        fixed = np.setdiff1d(np.arange(len(mass)), free)
        np.testing.assert_allclose(unit.ravel()[fixed], 0, atol=1e-8)
        disp = unit.ravel()[free]
        normalized.append(disp / np.sqrt(disp @ m @ disp))
    q = np.column_stack(normalized)
    # 测量节点形状是否满足不同程序独立组装的广义本征方程。
    omega2 = (np.array(frequencies) * 2 * np.pi) ** 2
    lhs, rhs = k @ q, m @ q * omega2
    residual = np.linalg.norm(lhs - rhs, axis=0) / np.linalg.norm(rhs, axis=0)
    np.testing.assert_allclose(q.T @ m @ q, np.eye(modes), atol=1e-6)
    print("max_modal_residual", float(residual.max()))
    if residual.max() > 1e-5:
        raise ValueError("振型归一化后未通过特征方程校验")
    return np.array(frequencies), q


def compare_external(external: Path, folder: Path, stem: str, nodes: list[int], free: list[int],
                     hz: np.ndarray, ref: np.ndarray, basis: np.ndarray, masses: np.ndarray,
                     k: np.ndarray) -> list[list]:
    """只消费已经计算完的外部结果。同一 BDF，按节点号和阶次对齐，去除任意整体符号、幅值。"""
    from pyNastran.op2.op2 import OP2
    import re

    # 两个试件均采用本端界面导出的逐节点振型。另用矩阵独立复核特征方程。
    beam = stem == "beam-modes"
    tag = "beam" if beam else "shaft"
    base = external / tag / tag
    if base.with_suffix(".bdf").read_bytes() != (folder / (stem + ".bdf")).read_bytes():
        raise ValueError("外部输入和界面输出不一致")
    text = base.with_suffix(".f06").read_text(encoding="latin-1")
    if "END OF JOB" not in text or "FATAL" in text:
        raise ValueError("外部计算未成功结束")
    table = text.split("R E A L   E I G E N V A L U E S", maxsplit=1)[1]
    data = []
    for line in table.splitlines():
        if re.match(r"^\s*\d+\s+\d+\s+[+-]?\d+\.\d+E[+-]\d+", line):
            data.append(line.split())
        if len(data) == len(hz):
            break
    np.testing.assert_array_equal([int(row[0]) for row in data], np.arange(1, len(hz)+1))
    printed = np.array([float(row[4]) for row in data])
    op = OP2(debug=False)
    op.read_op2(str(base.with_suffix(".op2")), build_dataframe=False)
    u = op.eigenvectors[1]
    np.testing.assert_array_equal(u.modes, np.arange(1, len(hz)+1))
    np.testing.assert_array_equal(sorted(u.node_gridtype[:, 0]), nodes)
    # 用特征值求频率，避免把部分读取器返回的角频率误作 Hz。
    frequency = np.sqrt(np.asarray(u.eigns, dtype=np.float64)) / (2 * np.pi)
    np.testing.assert_allclose(frequency, printed, rtol=1e-6, atol=0)
    np.testing.assert_allclose(frequency, ref, rtol=1e-6, atol=0)
    np.testing.assert_allclose(frequency, hz, rtol=1e-6, atol=0)
    # 先按实际编号排序。悬臂用非连续大编号，可检出错误的数组下标映射。
    permutation = np.argsort(u.node_gridtype[:, 0])
    vec = u.data[:, permutation, :3].astype(np.float64).reshape(len(hz), -1).T
    if vec.shape != (len(nodes)*3, len(hz)) or not np.isfinite(vec).all():
        raise ValueError("振型节点数量或平移分量无效")
    fixed = np.setdiff1d(np.arange(len(nodes)*3), free)
    np.testing.assert_allclose(vec[fixed], 0, atol=1e-9)
    a = vec[free, :]
    a /= np.sqrt(np.sum(a*a*masses[:, None], axis=0))
    b = basis.copy()
    b /= np.sqrt(np.sum(b*b*masses[:, None], axis=0))
    correlation = b.T @ (masses[:, None] * a)
    # 这两份小试件的特征值均可区分。重根需另比较子空间，不能按单列下结论。
    mac = np.diag(correlation) ** 2
    np.testing.assert_allclose(mac, 1, rtol=0, atol=1e-6)
    signed = a * np.sign(np.diag(correlation))
    normalized = signed / np.linalg.norm(signed.reshape(-1, 3, len(hz)), axis=1).max(axis=0)
    unit = b / np.linalg.norm(b.reshape(-1, 3, len(hz)), axis=1).max(axis=0)
    maxdiff = abs(unit-normalized).max(axis=0)
    np.testing.assert_allclose(maxdiff, 0, atol=1e-4)
    rhs = masses[:, None] * a * (2*np.pi*frequency)**2
    residual = np.linalg.norm(k @ a - rhs, axis=0) / np.linalg.norm(rhs, axis=0)
    if not np.isfinite(residual).all() or float(residual.max()) > 0.005:
        raise ValueError("外部振型未通过特征方程检查")
    err = abs(frequency / ref - 1)
    root = "工作台振型表"
    print(stem, "OP2", len(hz), "阶", len(nodes), "节点", "最大频率相对差", float(err.max()),
          "最小质量加权 MAC", float(mac.min()), "最大归一化分量差", float(maxdiff.max()),
          "最大特征方程相对残差", float(residual.max()))
    return [["悬臂" if beam else "双层轴套", i+1, ref[i], printed[i], frequency[i], err[i],
             root, mac[i], maxdiff[i], residual[i]] for i in range(len(hz))]


def check(folder: Path, stem: str, external: Path | None = None) -> list[list]:
    model = BDF(debug=False, log=None)
    model.read_bdf(str(folder / (stem + ".bdf")), validate=True, xref=True)
    case = model.subcases[1]
    if model.sol != 103 or getattr(model.params.get("POST"), "values", None) != [-1] or model.params["COUPMASS"].values != [-1]:
        raise ValueError("固定接口计算文件须请求模态结果文件并保留集中质量")
    disp, options = case.get_parameter("DISPLACEMENT")
    if disp != "ALL" or "PLOT" not in options:
        raise ValueError("应请求所有节点的振型分量")
    method = model.methods[case.get_parameter("METHOD")[0]]
    spcs = model.get_reduced_spcs(case.get_parameter("SPC")[0])
    nodes = sorted(model.nodes)
    if len(nodes) > 500:
        raise ValueError("稠密矩阵校核只供小型验算件使用")
    index = {node: i for i, node in enumerate(nodes)}
    fixed = {index[n] for s in spcs for n in s.node_ids if s.components == "123"}
    if {n for group in model.sets.values() for n in group.ids} != {nodes[i] for i in fixed} or len(fixed) < 3:
        raise ValueError("接口节点与边界约束不一致")
    check_inp_equivalence(folder / (stem + ".inp"), model, {nodes[i] for i in fixed}, method)
    size = 3 * len(nodes)
    stiffness = np.zeros((size, size))
    mass = np.zeros(size)
    for cell in model.elements.values():
        if cell.type != "CTETRA" or len(cell.node_ids) != 4:
            raise ValueError("本项校核只接受四节点四面体")
        material = model.materials[cell.Mid()]
        e, nu, rho = material.E(), material.Nu(), material.Rho()
        xyz = np.array([model.nodes[n].get_position() for n in cell.node_ids])
        jac = np.column_stack((np.ones(4), xyz))
        volume = np.linalg.det(jac) / 6
        if not (volume > 0 and e > 0 and rho > 0 and -1 < nu < 0.5):
            raise ValueError("无效单元或材料")
        grad = np.linalg.inv(jac)[1:].T
        # 直接从各向同性弹性张量逐节点装配 3x3 子块，不使用主程序的应变矩阵。
        mu = e / (2 * (1 + nu))
        lam = 2 * mu * nu / (1 - 2 * nu)
        for i, ni in enumerate(cell.node_ids):
            ii = 3 * index[ni]
            mass[ii:ii+3] += rho * volume / 4
            for j, nj in enumerate(cell.node_ids):
                jj = 3 * index[nj]
                stiffness[ii:ii+3, jj:jj+3] += volume * (
                    lam * np.outer(grad[i], grad[j]) + mu * np.outer(grad[j], grad[i])
                    + mu * np.dot(grad[i], grad[j]) * np.eye(3))
    free = [i for i in range(size) if i // 3 not in fixed]
    k = stiffness[np.ix_(free, free)]
    m = np.diag(mass[free])
    eigen, shapes = eigh(k, m, subset_by_index=(0, method.nd-1))
    hz = np.sqrt(eigen) / (2 * np.pi)
    # 截断后，实际保留的阶数可以小于请求的上限。频率和振型须使用同一组列。
    if method.v2 is not None:
        keep = hz <= method.v2
        hz, shapes = hz[keep], shapes[:, keep]
    if not len(hz) or not np.isfinite(hz).all():
        raise ValueError("指定频段没有可核对的实模态")
    total_mass_kg = mass.sum() * 1000 / 3
    if stem == "beam-modes":
        ref = np.atleast_1d(np.loadtxt(folder / "beam-modes.txt"))
        np.testing.assert_allclose(total_mass_kg, .05652, rtol=1e-10)
    else:
        check_sleeve_interfaces(folder, model)
        np.testing.assert_allclose(total_mass_kg, .1722651001525091, rtol=1e-9)
    table = "beam-modes.csv" if stem == "beam-modes" else "sleeves-modes.csv"
    if stem != "beam-modes" or external is not None or (folder / table).is_file():
        data, q = check_mode_table(folder, model, nodes, free, mass, len(hz), k, m, table)
        if stem == "beam-modes":
            np.testing.assert_allclose(data, ref, rtol=1e-8, atol=1e-8)
        ref = data
        singular = np.linalg.svd(shapes.T @ m @ q, compute_uv=False)
        print("minimum_mass_weighted_cosine", float(singular.min()))
        np.testing.assert_allclose(singular, 1, rtol=1e-6)
    if ref.shape != hz.shape:
        raise ValueError("输出频率数与指定频段内的模态数不同")
    np.testing.assert_allclose(hz, ref, rtol=1e-6, atol=1e-7)
    np.testing.assert_allclose(shapes.T @ m @ shapes, np.eye(len(hz)), atol=1e-11)
    print("nodes", len(nodes), "elements", len(model.elements), "fixed", len(fixed))
    print("independent_Hz", hz, "motion_Hz", ref)
    print("max_relative_error", float(np.max(np.abs(hz / ref - 1))))
    if external is None:
        return []
    return compare_external(external, folder, stem, nodes, free, hz, ref,
                            q, mass[free], k)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("cases", nargs="*", help="试件名，省略时按现有文件选择")
    parser.add_argument("--external", type=Path, help="已运行的两组外部结果，子目录 beam/beam.* 与 shaft/shaft.*")
    parser.add_argument("--csv", type=Path, help="可选，写出逐阶频率及振型对照表")
    args = parser.parse_args()
    if args.csv and not args.external:
        parser.error("--csv 仅适用于 --external")
    result = []
    cases = args.cases or [x for x in ("beam-modes", "sleeves-board") if (args.folder / (x + ".bdf")).is_file()]
    if not cases or not set(cases).issubset({"beam-modes", "sleeves-board"}):
        parser.error("需要 beam-modes 或 sleeves-board 的固定接口模型")
    for sample in cases:
        result.extend(check(args.folder, sample, args.external))
    if args.csv:
        with args.csv.open("w", encoding="utf-8-sig", newline="") as target:
            writer = csv.writer(target)
            writer.writerow(["试件","模态阶次","工作台_Hz","外部文本_Hz","外部OP2_Hz","频率相对差",
                             "振型对照来源","质量加权MAC","归一化分量最大差","外部振型相对残差"])
            writer.writerows(result)
