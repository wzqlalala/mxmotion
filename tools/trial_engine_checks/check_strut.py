"""六轮简化台架回归。仅使用导出结果与副本参数，不读写原始工程或影片。"""
import argparse
import csv
import json
import math
from pathlib import Path


def reference(k, c, dt, count):
    # 单位为 N、mm、s。运动质量 2000 kg 对应 2 N·s²/mm。
    def derivative(t, x, v):
        q = min(t/.18, 1.)
        load = 36000. * q*q*(3.-2.*q)
        return v, (load-k*x-c*v)/2.

    sub = max(1, round(dt/0.000025))
    h = dt/sub
    x = v = 0.
    for i in range(count):
        yield x, v, k*x+c*v
        for step in range(sub):
            t = (sub*i+step)*h
            v1, a1 = derivative(t, x, v)
            v2, a2 = derivative(t+h/2, x+h*v1/2, v+h*a1/2)
            v3, a3 = derivative(t+h/2, x+h*v2/2, v+h*a2/2)
            v4, a4 = derivative(t+h, x+h*v3, v+h*a3)
            x += h*(v1+2*v2+2*v3+v4)/6
            v += h*(a1+2*a2+2*a3+a4)/6


def results(path):
    with path.open(encoding="utf-8-sig",newline="") as file:
        rows = csv.reader(file)
        names = {v.rsplit("(",1)[-1][:-1]:i for i,v in enumerate(next(rows))}
        idx = [1, *[names[key] for key in ("sensors/1/SensorValue/0", "bodies/14/Velocity/2",
                                            "joints/9/ReactionForce/2", "springs/1/SignedForce/0",
                                            "springs/1/Deformation/0")]]
        for row in rows:
            value = tuple(float(row[j]) for j in idx)
            assert all(map(math.isfinite,value)), path
            yield value


def verify(folder, cases, dest, strict=True):
    groups = {}
    summary = []
    failed = []
    library = json.loads((cases/"练习目录.json").read_text(encoding="utf-8-sig"))
    for number, entry in enumerate(library, 1):
        if not entry["model"].startswith("test-"): continue
        p = folder/f"{number:02}.csv"
        if not p.exists(): continue
        m = json.loads((cases/entry["model"]).read_text(encoding="utf-8-sig"))["motionData"]
        setting = m["scenarios"][0]
        linear = setting["integratorType"]=="EULER_IMPLICIT_LINEARIZED"
        method = "线性化" if linear else "投影"
        spring = m["springs"][0]
        k = float(spring["stiffness"])
        cs = spring["damping"] if spring.get("dampingEnabled",False) else 0.
        cj = next(j for j in m["joints"] if j["id"]==8).get("friction",{}).get("translationDamping",0.)
        dt = setting["stepSize"]
        step = dt / ((setting.get("linearizedSubsteps") or 4) if linear else 1)
        frames = round(setting["endTime"]/dt)+1
        actual = list(results(p))
        assert len(actual)==frames, (p,frames,len(actual))
        exact = list(reference(k,cs+cj,dt,frames))
        max_dx = max_df = residual = spring_error = 0.
        for i,((t,x,v,fz,fs,ds),(xr,vr,fr)) in enumerate(zip(actual,exact)):
            assert abs(t-i*dt)<1.e-8
            max_dx=max(max_dx,abs(x-xr))
            max_df=max(max_df,abs(fz-fr))
            residual=max(residual,abs(fz-k*x-(cj+cs)*v))
            spring_error=max(spring_error,abs(fs-k*x-cs*v))
            assert abs(x+ds)<1.e-5
        j=round(.18/dt)
        _,x,v,fz,_,_=actual[j]
        xr,vr,fr=exact[j]
        dx=abs(x-xr)
        df=abs(fz-fr)
        if residual>.2 or spring_error>.01 or dx>.8 or df>450.:failed.append((number,dx,df,residual,spring_error))
        peak_x=max(a[1] for a in actual)
        peak_f=max(a[3] for a in actual)
        summary.append([number,method,k,cj,cs,1000*dt,1000*step,frames,x,xr,dx,v,vr,fz,fr,df,max_dx,max_df,residual,spring_error,
                        peak_x,max(a[0] for a in exact),peak_f,max(a[2] for a in exact)])
        if k==200 and cj+cs==20:
            cohorts=groups.setdefault(method,{}).setdefault(step,[])
            cohorts.append((dx,x,fz,actual))
    header="算例 方法 刚度_N每mm 移动副阻尼_Ns每mm 弹簧阻尼_Ns每mm 输出间隔_ms 积分步长_ms 帧数 压缩量_mm 参考压缩量_mm 压缩绝对差_mm 速度_mm每秒 参考速度_mm每秒 支座力_N 参考支座力_N 支座力绝对差_N 全程压缩最大差_mm 全程支座力最大差_N 全程力平衡残差_N 全程弹簧力最大差_N 峰值压缩_mm 参考峰值压缩_mm 峰值支座力_N 参考峰值支座力_N".split()
    with dest.open("w",encoding="utf-8-sig",newline="") as f:
        writer=csv.writer(f)
        writer.writerow(header)
        writer.writerows(summary)
    assert summary
    for method, steps in groups.items():
        last=math.inf
        for h,rows in sorted(steps.items(),reverse=True):
            dx=max(a[0] for a in rows)
            # 仅比较同一输出网格和共同的时段。
            spread=max((max(x)-min(x) for x in zip(*([p[1] for p in a[3]] for a in rows))),default=0.)
            print(f"{method} h={h*1000:g} ms  n={len(rows)}  压缩 {rows[0][1]:.7f} mm  误差 {dx:.7g} mm  分配差 {spread:.5g} mm")
            if dx>=last or spread>1.e-4:failed.append((method,h,dx,spread))
            last=dx
    print("工况",len(summary),"  力平衡与弹簧力最大残差 (N)",max(row[18] for row in summary),max(row[19] for row in summary))
    if strict:
        assert not failed,failed[:8]
        assert len(summary)==23 and all(len(steps)==3 for steps in groups.values()) and len(groups)==2
        assert all(len(rows)==3 for steps in groups.values() for rows in steps.values())


if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("folder",type=Path)
    p.add_argument("cases",type=Path)
    p.add_argument("out",type=Path)
    args=p.parse_args()
    verify(args.folder,args.cases,args.out)
