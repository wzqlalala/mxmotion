"""从两片弹性梁的四面体网格独立复算保持段，不读取求解器输出或模态文件。

用法  python check_flex_contact.py <练习目录>
依赖  Python 3.10+、NumPy
适用于单顶点、单三角面内接触和固定根端的小变形台架。
"""
from __future__ import annotations

import argparse
from collections import Counter
from itertools import combinations
import json
from pathlib import Path

import numpy as np


def coordinates(body):
    return np.asarray([[node[axis] for axis in "xyz"] for node in body["mesh"]["nodes"]], dtype=float)


def compliance(body, count):
    """常应变四面体，根截面固定，平动质量按体积分摊至顶点。返回 mm/N 和 Hz。"""
    x = coordinates(body)
    material = body["material"]
    e, nu = material["youngModulus"], material["poissonRatio"]
    shear = e / (2 * (1 + nu))
    lam = e * nu / ((1 + nu) * (1 - 2 * nu))
    d = np.diag([2 * shear] * 3 + [shear] * 3)
    d[:3, :3] += lam
    stiffness = np.zeros((x.size, x.size))
    mass = np.zeros(x.size)
    for ids in body["mesh"]["tetrahedra"]:
        f = np.column_stack((np.ones(4), x[ids]))
        volume = abs(np.linalg.det(f)) / 6
        if volume <= 1.e-12:
            raise ValueError("存在退化四面体")
        strain = np.zeros((6, 12))
        for i, (a, b, c) in enumerate(np.linalg.inv(f)[1:, :].T):
            strain[:, i * 3:i * 3 + 3] = [
                [a, 0, 0], [0, b, 0], [0, 0, c], [b, a, 0], [0, c, b], [c, 0, a]
            ]
        dofs = (3 * np.array(ids)[:, None] + np.arange(3)).ravel()
        stiffness[np.ix_(dofs, dofs)] += volume * (strain.T @ d @ strain)
        mass[dofs] += volume * material["density"] / 4
    root = (3 * np.array(body["attachGroups"][0])[:, None] + np.arange(3)).ravel()
    free = np.setdiff1d(np.arange(x.size), root)
    scale = mass[free] ** -.5
    k = stiffness[np.ix_(free, free)]
    # 刚度从 N/mm 换为 mN/mm，使质量矩阵可直接使用 kg。
    freq2, modes = np.linalg.eigh(1000 * scale[:, None] * k * scale)
    if freq2.min() <= 0:
        raise ValueError("固定端或质量矩阵不完整")
    c = np.zeros_like(stiffness)
    if count:
        phi = scale[:, None] * modes[:, :count]
        c[np.ix_(free, free)] = (phi * (1000 / freq2[:count])) @ phi.T
    else:
        c[np.ix_(free, free)] = np.linalg.inv(k)
    return c, np.sqrt(freq2) / (2 * np.pi)


def find_face(body, tip):
    """在外表面中按初始垂足选取朝上的三角形。"""
    faces = Counter(tuple(sorted(face))
                    for tet in body["mesh"]["tetrahedra"] for face in combinations(tet, 3))
    x = coordinates(body)
    for indices, n in faces.items():
        if n != 1:
            continue
        tri = x[list(indices)]
        if not np.allclose(tri[:, 2], x[:, 2].max()):
            continue
        w = np.linalg.solve(np.vstack((tri[:, 0], tri[:, 1], np.ones(3))), [*tip[:2], 1.])
        if min(w) > 1.e-8:
            return np.array(indices), tri, w
    raise ValueError("初始垂足须在顶面三角形内部")


def reference(data, count=None, travel=.5):
    """独立求解五个未知量。力的三个分量及下片三角面上的两个重心坐标。"""
    objects = data["autoFlexBodies"]
    lower, upper = objects[0], objects[1] if len(objects) > 1 else None
    pair = data["contacts"][0]
    if pair["forceExponent"] != 1 or pair["frictionEnabled"]:
        raise ValueError("此解析对照仅用于法向线性接触")
    stiffness = pair["stiffness"] * (.5 if pair["flexSampling"] == "Balanced" else 1.)
    c, freq = compliance(lower, lower["modeCount"] if count is None else count)
    if upper:
        x = coordinates(upper)
        j = int(np.argmin(x[:, 2]))
        tip = x[j]
        cu, _ = compliance(upper, upper["modeCount"] if count is None else count)
        cu = cu[j * 3:j * 3 + 3, j * 3:j * 3 + 3]
    else:
        # 刚性压头的 CAD 顶点坐标，独立于结果和柔性体网格。
        tip = np.array([79.5, .25, 4.2])
        cu = np.zeros((3, 3))
    indices, tri, initial = find_face(lower, tip)
    dofs = (indices[:, None] * 3 + np.arange(3)).ravel()
    cl = c[np.ix_(dofs, dofs)]
    end = tip - [0., 0., travel]

    def residual(q, detail=False):
        force = q[:3]
        w = np.array([1 - q[3] - q[4], q[3], q[4]])
        du = cu @ force
        dl = -(cl @ np.kron(w, force)).reshape(3, 3)
        surface = tri + dl
        normal = np.cross(surface[1] - surface[0], surface[2] - surface[0])
        normal /= np.copysign(np.linalg.norm(normal), normal[2])
        foot = w @ surface
        point = end + du
        delta = foot - point
        depth = max(0., normal @ delta)
        if detail:
            if np.min(w) < 1.e-5 or depth <= 0:
                raise ValueError("接触点离开预期三角形或已分离")
            return dict(NormalForce=np.linalg.norm(force), ContactForce=force,
                        ContactPoint=(foot + point) * .5, ContactNormal=normal, Penetration=depth,
                        ContactDisplacementA=du, ContactDisplacementB=w @ dl,
                        ContactElasticEnergy=stiffness * depth * depth * .0005,
                        lowerHz=freq[:2], weights=w, triangle=indices)
        return np.r_[force - stiffness * depth * normal, (surface[1:] - surface[0]) @ delta]

    q = np.r_[0., 0., 3., initial[1:]]
    for _ in range(15):
        r = residual(q)
        if np.linalg.norm(r) < 1.e-11:
            return residual(q, True)
        step = np.eye(5) * 1.e-6
        jac = np.column_stack([(residual(q + h) - residual(q - h)) / 2.e-6 for h in step])
        q -= np.linalg.solve(jac, r)
    raise ArithmeticError("局部平衡未收敛")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    paths = [args.folder / (stem + ".motion.json") for stem in ("press-rf", "press-ff", "press-ff-stiff")]
    for path in paths:
        data = json.loads(path.read_text(encoding="utf-8-sig"))["motionData"]
        print(path.name)
        for count in [4, 8, 12, 16, 0]:
            ref = reference(data, count)
            print(f"{count or '全阶'}  F={ref['NormalForce']:.8f} N  "
                  f"δ={ref['Penetration']:.8f} mm  "
                  f"上片弹性位移 Z={ref['ContactDisplacementA'][2]:.8f} mm  "
                  f"下片弹性位移 Z={ref['ContactDisplacementB'][2]:.8f} mm")


if __name__ == "__main__":
    main()
