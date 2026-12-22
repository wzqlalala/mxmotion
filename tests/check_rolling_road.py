"""从道面文件、运动体位姿及单位重新计算定高滚动台的接地点与三向力。"""
import csv
import hashlib
import json
import math
import re
import sys
from collections import defaultdict
from pathlib import Path


out = Path(sys.argv[1] if len(sys.argv)>1 else "build-next/measurement_out")
root = Path(sys.argv[2] if len(sys.argv)>2 else "docs/examples/measurement")
def load(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


model = json.loads((root/"rolling-road.motion.json").read_text(encoding="utf-8-sig"))
tire, road = model["pluginExtensions"]["vehicle"]["entities"]
file = root/"rolling-road-grid.csv"
assert hashlib.sha256(file.read_bytes()).hexdigest() == road["params"]["sourceSha256"]
elevations = {(int(r["x_mm"]),int(r["y_mm"])):float(r["z_mm"]) for r in load(file)}
assert len(elevations)==707 and elevations == {(x,y):z for x,y,z in road["params"]["samples"]}
assert abs(elevations[0,0]-16)<1e-9
assert all(abs(elevations[x,y]-elevations[x,0]-.0125*y)<1.e-9 for x,y in elevations)
errors=defaultdict(float)
def check(name,a,b):
    assert math.isfinite(a) and math.isfinite(b)
    errors[name]=max(errors[name],abs(a-b))


def section(x):
    x0 = min(1470,30*math.floor(x/30))
    h = elevations[x0,0]
    slope = (elevations[x0+30,0]-h)/30.
    scale = math.hypot(1.,.0125,slope)
    return h+(x-x0)*slope, slope, (-slope/scale,-.0125/scale,1./scale)


def check_sample(row,x,y,z,normal):
    for k,u in zip(("station_mm","lateral_mm","height_mm","world_x_mm","world_y_mm","world_z_mm"),(x,y,z,x,y,z)):
        check("采样 mm",float(row[k]),u)
    for k,u in zip(("nx","ny","nz"),normal):
        check("采样法向",float(row[k]),u)


grid = load(out/"rolling-road-samples.csv")
sine = load(out/"road-sine.csv")
assert len(grid)==707 and len(sine)==965
for row,(x,y) in zip(grid,elevations):
    _,_,normal=section(x)
    check_sample(row,x,y,elevations[x,y],normal)
for i,row in enumerate(sine):
    x = -1000 + 2000*(i%193)/192
    y = -300+150*(i//193)
    k = math.tau/1000
    du = 18*k*math.cos(k*x)
    normal=(-du/math.hypot(1,du),0,1/math.hypot(1,du))
    check_sample(row,x,y,18*math.sin(k*x),normal)

rows = load(out/"rolling-road-force.csv")
arrows = load(out/"rolling-road-annotations.csv")
assert len(rows)==601 and len(arrows)==1803
for i,row in enumerate(rows):
    dt = float(row["时间 [s]"])
    t = min(1.,max(0.,(dt-.06)/1.08))
    values={re.search(r"\(([^()]*)\)$",k)[1]:float(v) for k,v in row.items() if k.endswith(")") and v}
    def body(key,j):
        return values[f"bodies/2/{key}/{j}"]
    def result(key):
        return values[f"tires/1/{key}/0"]
    center=tuple(body("Position",j) for j in range(3))
    check("位移 mm",center[0],-1035+2070*t*t*(3.-2.*t))
    check("位移 mm",center[2],315.)
    check("位移 mm",center[1],0.)
    vx = body("Velocity",0)
    omega = math.radians(body("AngularVelocity",1))
    if i in (0,600):
        assert abs(vx)<1.e-6 and abs(omega)<1.e-6
    h,slope,n=section(center[0])
    m = math.hypot(1.,slope)
    direction = (1/m,0.,slope/m)
    across = (n[1]*direction[2],n[2]*direction[0]-n[0]*direction[2],-n[1]*direction[0])
    r = (315.-h)/m
    point = (center[0]+r*direction[2],0.,center[2]-r*direction[0])
    normal_load = 150*(325.-r)*math.hypot(n[0],n[2])
    speed = vx/m
    spin_speed=omega*r
    denom=max(abs(speed),abs(spin_speed),100.)
    f1 = 30000.*(spin_speed-speed)/denom
    f2 = -62000*math.atan2(vx*across[0],max(abs(speed),100.))+6000*math.asin(n[1])*(speed**2/(speed**2+10000.))
    factor = min(1.,normal_load*.85/max(math.hypot(f1,f2),1.e-12))
    comp = dict(Fx=factor*f1,Fy=factor*f2,Fz=normal_load)
    axes = dict(Fx=direction,Fy=across,Fz=n)
    assert result("Contact")==1
    for j,key in enumerate("XYZ"):
        check("接地点 mm",result("Point"+key),point[j])
        check("世界力 N",result("WorldF"+key.lower()),sum(comp[axis]*axes[axis][j] for axis in axes))
    for item in arrows[i*3:i*3+3]:
        key=item["通道"].split("/")[2]
        check("接地力 N",float(item["数值"]),comp[key])
        check("接地力 N",result(key),comp[key])
        for j,k in enumerate("XYZ"):
            check("接地点 mm",float(item[f"A {k} [mm]"]),point[j])
            check("箭头 N",float(item[f"F{k.lower()} [N]"]),axes[key][j]*comp[key])
print(f"{len(grid)+len(sine)} 个坐标和法向，{len(rows)} 帧，{len(arrows)} 条力标注")
print("，".join(f"{k} 最大偏差 {v:.6g}" for k,v in errors.items()))
for name,value in errors.items():
    assert value<(1.e-5 if name.endswith("N") else 1.e-7),(name,value)
