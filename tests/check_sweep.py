"""Check the swept surface independently against its binary STL and the recorded poses."""
import csv
import json
import struct
import sys
from pathlib import Path
from collections import Counter
from math import dist, isclose, sqrt, fsum

p = Path(sys.argv[1] if len(sys.argv) >= 2 else "build-next/measurement_out")
stem = sys.argv[2] if len(sys.argv) >= 3 else "envelope"
edge, half, nodes, facets, volumes = Counter(), Counter(), {}, set(), []
dot = lambda a,b: sum(x*y for x,y in zip(a,b))
minus = lambda a,b: tuple(x-y for x,y in zip(a,b))
def cross(a,b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
rings = {}
stl_volumes = []
with (p/(stem+".stl")).open("rb") as stl, (p/(stem+"-surface.csv")).open(encoding="utf-8-sig", newline="") as stream:
    assert stl.read(80).startswith(b"MxSim.Motion")
    count, = struct.unpack("<I", stl.read(4))
    for i,r in enumerate(csv.DictReader(stream),1):
        assert i == int(r["triangle_id"])
        ids = tuple(int(r[a+"_id"]) for a in "abc")
        assert len(set(ids)) == 3 and tuple(sorted(ids)) not in facets
        facets.add(tuple(sorted(ids)))
        f = struct.unpack("<12fH", stl.read(50))
        normal = tuple(float(r["n"+k]) for k in "xyz")
        assert dist(normal,f[:3]) < 1.e-7
        for j,idx in enumerate(ids):
            other = ids[(j+1)%3]
            edge[tuple(sorted((idx,other)))]+=1
            half[(idx,other)]+=1
            arc = rings.setdefault(idx, {})
            assert other not in arc,"同一条有向边重复使用"
            arc[other] = ids[(j+2)%3]
            v = tuple(float(r["abc"[j]+k+"_mm"]) for k in "xyz")
            assert nodes.setdefault(idx,v) == v
            assert dist(v,f[3+3*j:6+3*j]) < max(1.e-6,1.2e-7 * sqrt(dot(v,v)))
        a,b,c=(nodes[n] for n in ids)
        assert dot(normal,cross(minus(b,a),minus(c,a))) > 0
        volumes.append(dot(a,cross(b,c))/6.)
        stl_volumes.append(dot(f[3:6],cross(f[6:9],f[9:12]))/6.)
    assert count == i and len(facets) == count and stl.read() == b""
    assert all(half[v,u]==n for (u,v),n in half.items()),"存在未闭合边或朝向错误"
    assert isclose(fsum(volumes),float(r["volume_mm3"]),rel_tol=1.e-9,abs_tol=1.e-6)
    assert all(n==2 for n in edge.values()), "存在多面共边"
    assert len(set(nodes.values())) == len(nodes), "坐标重复"
    assert isclose(fsum(stl_volumes),fsum(volumes),rel_tol=1.e-6)
    for idx, ring in rings.items():
        start = k = next(iter(ring))
        while k in ring:
            k = ring.pop(k)
        assert k == start and not ring, f"顶点 {idx} 周围未形成单个闭环"
with (p/(stem+"-poses.csv")).open(encoding="utf-8-sig",newline="") as stream:
    times = {}
    for i,r in enumerate(csv.DictReader(stream),1):
        bid,t=int(r["body_id"]),float(r["time_s"])
        assert times.get(bid,-1.e99)<t
        times[bid]=t
        assert int(r["from_frame"]) <= int(r["to_frame"])
        assert bool(int(r["interpolated"])) == (r["from_frame"] != r["to_frame"])
        assert abs(sum(float(r["q"+k])**2 for k in "wxyz")-1) < 1.e-8
print(f"{stem} 外表面 {len(nodes)} 点 {count} 片，开边数 0，多面共边数 {sum(n!=2 for n in edge.values())}，"
      f"有向体积 {fsum(volumes):.12g} mm³，{i} 个姿态，{len(times)} 个运动体")

meta = p/(stem+".json")
if meta.is_file():
    data = json.loads(meta.read_text(encoding="utf-8-sig"))
    assert data["vertices"]==len(nodes) and data["triangles"]==count and data["poses"]==i
    assert data["edgeContacts"]==data["cornerContacts"]==0
    assert isclose(fsum(volumes),data["occupiedCells"]*data["cell_mm"]**3,rel_tol=1.e-9)
    assert isclose(fsum(volumes),data["volume_mm3"],rel_tol=1.e-9)
    if stem=="sweep-seven":
        raw = json.loads((p/(stem+"-raw.json")).read_text(encoding="utf-8-sig"))
        assert raw["edgeContacts"]==2 and data["filledCells"]==2 and i==117 and len(times)==3
        assert isclose(data["volume_mm3"]-raw["volume_mm3"], data["filledCells"]*data["cell_mm"]**3,rel_tol=1.e-9)
if "--step" in sys.argv:
    from OCP.STEPControl import STEPControl_Reader
    from OCP.BRepCheck import BRepCheck_Analyzer
    from OCP.BRepGProp import BRepGProp
    from OCP.GProp import GProp_GProps
    from OCP.IFSelect import IFSelect_RetDone
    from OCP.TopExp import TopExp_Explorer
    from OCP.TopAbs import TopAbs_SOLID
    step = STEPControl_Reader()
    assert step.ReadFile(str(p/("转动凸起 近似包络.stp" if stem=="envelope" else stem+".stp"))) == IFSelect_RetDone and step.TransferRoots()
    shape = step.OneShape()
    assert BRepCheck_Analyzer(shape).IsValid()
    iterator,solid_volumes = TopExp_Explorer(shape, TopAbs_SOLID),[]
    while iterator.More():
        props = GProp_GProps()
        BRepGProp.VolumeProperties_s(iterator.Current(), props)
        assert props.Mass() > 0
        solid_volumes.append(props.Mass())
        iterator.Next()
    if meta.is_file():
        assert data["blocks"] == len(solid_volumes)
    assert isclose(fsum(solid_volumes),fsum(volumes),rel_tol=1.e-8)
    print(f"STEP 共 {len(solid_volumes)} 个有效实体，{fsum(solid_volumes):.12g} mm³，二进制 STL 为 {fsum(stl_volumes):.12g} mm³")
