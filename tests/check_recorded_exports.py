"""核对试用录制中保存的文件。第一个参数为解压后的 PPT 素材目录，第二个参数为复算输出目录。"""
import csv
import io
import json
import math
import struct
import sys
import zlib
from pathlib import Path

def read_locked(file):
    raw=file.read_bytes()
    assert raw[:4]==b"MXMR"
    payload=zlib.decompress(raw[8:])
    assert len(payload)==int.from_bytes(raw[4:8],"big")
    stream=io.BytesIO(payload)
    def number(): return struct.unpack(">i",stream.read(4))[0]
    def real(): return struct.unpack(">d",stream.read(8))[0]
    def data():
        size=number()
        assert -1<=size<=len(payload)
        return stream.read(max(0,size))
    def label():return data().decode("utf-16-be")
    assert number()==2
    sid=number()
    model=json.loads(data())
    frames=number()
    assert frames==51
    for i in range(frames):
        t=real()
        assert abs(t-.01*i)<1e-10
        nb=number()
        assert nb>0
        for b in range(nb):
            number()
            assert all(math.isfinite(real()) for _ in range(13))
        nj=number()
        assert nj>0
        for j in range(nj):
            number()
            assert math.isfinite(real()) and math.isfinite(real())
    count=number()
    columns={}
    for i in range(count):
        group,n,var,unit,m=label(),number(),label(),label(),number()
        assert number()==m*frames
        readings=[real() for _ in range(m*frames)]
        assert all(map(math.isfinite,readings))
        columns[group,n,var]=readings
    assert number()==0
    termination=number()
    run_id=label()
    attempted=real()
    diagnostic=[label() for _ in range(number())]
    events=json.loads(data())
    assert run_id and abs(columns["sensors",12,"SensorValue"][-3]-10)<1e-7
    return len(columns),t,attempted,termination,events[-1]

def rows(path):
    with path.open(encoding="utf-8-sig",newline="") as f:
        return list(csv.reader(f))

def verify(root,out):
    def recorded(i,pattern="*"):
        path,=(root/"数据").glob(f"{i:02d}_*/录制导出/{pattern}")
        return path
    pairs=[
        (10,"*.bdf","sleeves-board.bdf"),(10,"*.inp","sleeves-board.inp"),
        (10,"*.csv","sleeves-board.csv"),(11,"*.csv","beam-0-stress.csv"),
        (28,"*.csv","spatial-fourbar-study.csv"),(34,"*.csv","rolling-road-samples.csv"),
        (39,"*.csv","sleeves-modes.csv")]
    for i,mask,sample in pairs:
        assert recorded(i,mask).read_bytes()==(out/sample).read_bytes(),(i,sample)
        print(i,sample,"与复算文件逐字节一致")
    for i,case,count in ((35,"rolling-road",1803),(38,"sleeves",202)):
        a,b=rows(recorded(i)),rows(out/(case+"-annotations.csv"))
        assert len(a)==len(b)==count+1
        assert a[0][-1]==b[0][-1]=="运行编号"
        assert all(x[:-1]==y[:-1] for x,y in zip(a,b))
        print(i,count,"行，除运行编号外逐列一致")

    force=rows(recorded(37))[1:]
    assert len(force)==102
    peak=0.
    for j in range(51):
        a,b=force[2*j:2*j+2]
        assert a[7]=="标尺" and b[7]=="力" and a[:2]==b[:2]
        gap=math.dist(tuple(map(float,a[8:11])),tuple(map(float,a[11:14])))
        actual=float(b[5])
        expected=max(100-gap,0)*25
        assert abs(gap-float(a[5]))<1e-8
        peak=max(peak,abs(actual-expected),abs(math.hypot(*map(float,b[14:17]))-expected))
    assert abs(actual-250)<1e-7 and peak<1e-7
    print(37,"实改 25 N/mm，51 帧标尺及力矢量与独立计算最大差",peak,"N")
    n,t,attempt,termination,event=read_locked(recorded(40))
    assert n and abs(t-.5)<1e-9 and termination==9 and event["event"]=="机构锁止"
    assert abs(event["time"]-t)<1e-9 and event["sourceId"]==2 and abs(event["target"]-30)<1e-9
    print(40,"51 帧，",n,"个原始通道。末帧",t,"s，",event["reason"])
    marker=rows(recorded(41))
    path=rows(out/"probe-path.csv")[1:]
    assert len(marker)==202 and len(path)==201
    assert len(marker[0])==3 and "[cm] (markers/1/Displacement/-1)" in marker[0][2]
    origin=tuple(map(float,path[0][1:4]))
    err=0.
    for frame,(p,r) in enumerate(zip(path,marker[1:]),1):
        assert int(r[0])==frame and abs(float(p[0])-float(r[1]))<1e-10
        delta=math.dist(tuple(map(float,p[1:4])),origin)
        err=max(err,abs(delta-10*float(r[2])))
    assert err<1e-7
    print(41,"201 帧，末帧",marker[-1][2],"cm，与指定点坐标重算的最大差",err,"mm")
    pair=rows(recorded(42))
    ref=rows(out/"rolling-road-force.csv")
    assert len(pair)==102 and len(pair[0])==4 and "I 端位移" in pair[0][2] and "J 端位移" in pair[0][3]
    indices=[ref[0].index(h) for h in pair[0]]
    err=0.
    for frame,row in enumerate(pair[1:],251):
        assert int(row[0])==frame and row==[ref[frame][j] for j in indices]
        t=float(row[1])
        u=(t-.06)/(1.14-.06)
        err=max(err,abs(float(row[2])-2070*u*u*(3-2*u)),abs(float(row[3])))
    assert err<1e-7 and abs(float(pair[1][1])-.5)<1e-10 and abs(float(pair[-1][1])-.7)<1e-10
    print(42,"只输出第 251 至 351 帧的两条 X 位移。与驱动曲线最大差",err,"mm")

if __name__=="__main__":
    verify(Path(sys.argv[1]),Path(sys.argv[2]))
