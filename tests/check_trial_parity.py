"""双端算例结构与数值回归。参数均为已解压的目录，仅读取工程和结果文件。"""
import argparse
import csv
import json
import math
import zipfile
from pathlib import Path

def model(path):
    if path.suffix==".zip":
        with zipfile.ZipFile(path) as files:
            name,=[s for s in files.namelist() if s.endswith(".motion.json")]
            return json.loads(files.read(name).decode("utf-8-sig"))
    return json.loads(path.read_text(encoding="utf-8-sig"))

def csv_rows(path):
    with path.open(encoding="utf-8-sig",newline="") as f:
        return list(csv.reader(f))

def check_models(lhs,rhs):
    cases=model(lhs/"练习目录.json")
    peer_cases=model(rhs/"练习目录.json")
    # 先核对完整集合，再比较内容。目录缺项或磁盘有未登记的练习均须报错。
    assert len(cases)==len(peer_cases)>=38
    for folder,rows in ((lhs,cases),(rhs,peer_cases)):
        actual={p.name for p in folder.iterdir() if p.name.endswith((".motion.json",".zip"))}
        expected={r["model"] for r in rows}
        assert len(expected)==len(rows) and actual==expected,(folder,actual^expected)
    assert [row["title"][:2] for row in cases]==[row["title"][:2] for row in peer_cases]==[f"{i:02d}" for i in range(1,len(cases)+1)]
    assert [row["model"].replace(".zip",".motion.json") for row in cases]==[row["model"] for row in peer_cases]
    for item in cases:
        name=item["model"]
        case=item["title"][:2]
        m,n=model(lhs/name),model(rhs/name.replace(".zip",".motion.json"))
        if case in ("09","22"):
            for data in (m,n):
                result=data["motionData"]["designOptimization"]["result"]
                for key in ("assemblyHash","modelHash","title"):
                    del result[key]
            assert m==n,name
            print(case,"寻优输入、约束、轨迹、候选、评估及收敛记录一致")
        elif case in ("08","16"):
            # 两个几何内核各自持久化实体索引、签名和实例局部位置。另核对工况和传感器读数。
            x,y=m["motionData"],n["motionData"]
            for data in (x,y):
                if case=="08":
                    for group,idx,key in (("bodies",1,"centerOfMass"),("joints",0,"origin"),("scalarForces",0,"localI")):
                        ref=data[group][idx]["cadReferences"][key]
                        for k in ("local","nodeId","signature"):
                            del ref[k]
                    surface=data["sensors"][1]["surfaceRef"]
                else:
                    surface=data["vectorForces"][0]["pressureFace"]
                for k in ("nodeId","signature"):
                    del surface[k]
            assert x==y,name
            print(case,"除装配引用外的物理定义一致")
        else:
            assert m==n,name
            print(case,"工程一致",name)
    steps=list(lhs.glob("*.step"))
    for f in steps:
        assert f.read_bytes()==(rhs/f.name).read_bytes(),f.name
    print("同名 STEP 逐字节匹配",len(steps))
    sections={f.name for f in lhs.glob("*.mxsection.json")}
    assert sections=={f.name for f in rhs.glob("*.mxsection.json")}=={"press-jacket-46.mxsection.json","slide-jacket-7.mxsection.json"}
    for name in sections:
        assert (lhs/name).read_bytes()==(rhs/name).read_bytes(),name
    print("成品截面逐字节匹配",len(sections))

def channel_ids(header):
    return [s.rsplit("(",1)[-1].rstrip(")") for s in header]

def maxerr(a,b):
    assert len(a)==len(b) and a
    errors=[abs(float(x)-float(y)) for x,y in zip(a,b)]
    assert all(map(math.isfinite,errors))
    return max(errors)

def compare_columns(label,left,right,indices,expected):
    assert len(left)==len(right)==expected+1,(label,len(left),len(right))
    keys=channel_ids(right[0])
    cols=[1 if key=="time" else keys.index(key) for key in indices]
    assert len(set(cols))==len(cols)==len(left[0])
    err=[maxerr([row[i] for row in left[1:]],[row[j] for row in right[1:]]) for i,j in enumerate(cols)]
    assert max(err)<1e-7,(label,max(err))
    print(label,expected,"帧",len(cols),"列最大绝对差",format(max(err),".6g"))
    return err

def check_results(out,standard,flex):
    a=csv_rows(out/"guide-pin-ruler.csv")
    b=[r for r in csv_rows(standard/"marks-08.csv")[1:] if r[2]=="sensors/13/SensorValue/0"]
    assert len(a)-1==len(b)==51
    errors=[maxerr(x,[y[1],*y[8:14],y[5]]) for x,y in zip(a[1:],b)]
    assert max(errors)<1e-8 and maxerr([a[1][-1],a[-1][-1]],[6,2])<1e-8
    print("08 标尺两端和间隙 51 帧最大绝对差",max(errors),"mm")
    pressure=csv_rows(standard/"16.csv")
    index=channel_ids(pressure[0]).index("sensors/41/SensorValue/0")
    assert len(pressure)==52 and all(abs(float(r[index])+20)<1e-8 for r in pressure[1:])
    check=(out/"measurement.txt").read_text(encoding="utf-8-sig")
    assert "PASS A01 B10 随包导入复算 平面压力.zip" in check and "合力 -20 N 支座 20 N" in check
    print("16 面积 2000 mm²、0.01 MPa，法向合力 −20 N，支座 20 N")
    first=csv_rows(out/"sleeves-annotations.csv")
    second=csv_rows(flex/"marks-18.csv")
    assert len(first)==len(second)==203 and first[0]==second[0]
    peak=[0.]*7
    for x,y in zip(first[1:],second[1:]):
        assert x[:5]==y[:5] and x[6:8]==y[6:8] and x[11:14]==y[11:14]
        for i,j in enumerate([5,8,9,10,14,15,16]):
            peak[i]=max(peak[i],maxerr([x[j]],[y[j]]))
    assert max(peak)<1e-7
    print("18 反力标注 202 行，模值 N、三坐标 mm、三向分量 N 的最大绝对差依次为",peak)
    for p,q in (("sleeves-board.csv","sleeves-board.csv"),("sleeves-modes.csv","sleeves-modes.csv"),("beam-0-stress.csv","峰值包络.csv")):
        left=csv_rows(out/p)
        assert left==csv_rows(flex/q),p
        print(p,len(left)-1,"行逐项匹配")
    compare_columns("20 翼段",csv_rows(out/"aero-panel.csv"),csv_rows(standard/"20.csv"),
                    ["time"]+[f"vectorForces/6/{v}/0" for v in ("AirSpeed","DynamicPressure","Incidence","Lift","Drag","Fx","Fz","My")],201)
    c=[f"hydraulicCylinders/{i}/{v}/0" for v in ("StrokeChange","AxisDisplacement","AxisVelocity","AxisForce") for i in (1,2)]
    compare_columns("21 正反装双缸",csv_rows(out/"cylinder-direction.csv"),csv_rows(standard/"21.csv"),
                    ["time",*c,"hydraulicCylinders/1/PressureA/0","hydraulicCylinders/1/PressureB/0"],361)
    l,r=csv_rows(out/"rolling-road-force.csv"),csv_rows(standard/"23.csv")
    assert l[0]==r[0] and len(l[0])==385, "定高滚动的通道列名、单位或顺序不一致"
    for i in (0,1):
        assert channel_ids(l[0]).count(f"drives/{i}/MechanicalPower/0")==1, "驱动功率通道缺失或重复"
    compare_columns("23 定高滚动，列名、单位和顺序相同",l,r,channel_ids(l[0]),601)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for arg in ("next_models","mx_models","next_results","mx_results","mx_flex_results"):
        parser.add_argument(arg,type=Path)
    args=parser.parse_args()
    check_models(args.next_models,args.mx_models)
    check_results(args.next_results,args.mx_results,args.mx_flex_results)
