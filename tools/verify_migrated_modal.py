"""独立的小变形固定端参照。仅用于夹持连杆静止释放试验，几何非线性未计入。"""
import numpy as np
import argparse
import csv
from pathlib import Path

def read_matrix(p):
    lines=p.read_text(encoding='ascii').splitlines()
    data={}
    i=0
    while i<len(lines):
        f=lines[i].split();i+=1
        if len(f)<6 or f[1] not in ['SPARSE','FULL']: continue
        if f[1]=='SPARSE':
            r,c,n=map(int,f[2:5])
            a=np.zeros((r,c))
            for _ in range(n):
                row,col,value=lines[i].split();i+=1
                a[int(row)-1,int(col)-1]=float(value)
        else:
            r,c,n=map(int,f[3:6])
            values=[]
            while len(values)<n:
                values+=list(map(float,lines[i].split()));i+=1
            a=np.reshape(values,(r,c),order='F' if f[2]=='CORDER' else 'C')
        data[f[0]]=a
    return data

def spin(p):
    x,y,z=p
    return np.array([[0,-z,y],[z,0,-x],[-y,x,0]])

def solve_fixed(mtx,ts,first=302,last=303,damping=.02):
    data=read_matrix(mtx)
    n=len(data['SELMOD']); size=6+n
    M=np.zeros((size,size));K=M.copy();D=M.copy()
    M[:3,:3]=data['INVAR1'][0,0]*np.eye(3)
    M[:3,3:6]=-spin(data['INVAR2'].ravel())
    M[:3,6:]=data['INVAR3']
    M[3:6,6:]=data['INVAR4']
    M+=M.T-np.diag(M.diagonal())
    M[3:6,3:6]=data['INVAR7']
    M[6:,6:]=data['INVAR6']
    K[6:,6:]=data['GENSTIFF']*1000
    assert np.allclose(M,M.T) and np.allclose(K,K.T)
    # 由自由振型产生质量正交的阻尼矩阵，再施加边界。禁止给约束后的模态重新指定相同阻尼比。
    def modes(m,k):
        f=np.linalg.inv(np.linalg.cholesky(m))
        w2,z=np.linalg.eigh(f@k@f.T)
        assert w2.min()>0
        return np.sqrt(w2), f.T@z
    w,shapes=modes(M[6:,6:],K[6:,6:])
    D[6:,6:]=(M[6:,6:]@shapes*(2*damping*w))@shapes.T@M[6:,6:]
    nodes=data['SELNOD']
    def at(node):
        h=np.where(nodes[:,0]==node)[0].item()
        J=np.eye(6,size)
        J[:3,3:6]=-spin(nodes[h,1:4])
        J[:3,6:]=data['T_MODE'][:,h*n:(h+1)*n]
        J[3:,6:]=data['R_MODE'][:,h*n:(h+1)*n]
        return J,nodes[h,1:4]
    A,x0=at(first);B,x1=at(last)
    N=np.vstack((np.linalg.solve(A[:,:6],-A[:,6:]),np.eye(n)))
    assert np.linalg.norm(A@N)<1.e-9
    F=-9806.65*M[:,1]
    m=N.T@M@N;k=N.T@K@N;d=N.T@D@N;f=N.T@F
    # 线性二阶系统按特征指数在指定时刻精确取值。
    eq=np.linalg.solve(k,f)
    eig,v=np.linalg.eig(np.block([[np.zeros_like(k),np.eye(n)],[-np.linalg.solve(m,k),-np.linalg.solve(m,d)]]))
    coeff=np.linalg.solve(v,np.r_[-eq,np.zeros(n)])
    state=(v@(coeff[:,None]*np.exp(eig[:,None]*ts[None,:]))).real
    coord,rate=state[:n]+eq[:,None],state[n:]
    acc=np.linalg.solve(m,f[:,None]-d@rate-k@coord)
    reaction=np.linalg.solve(A[:,:6].T,(M@N@acc+K@N@coord+D@N@rate-F[:,None])[:6])
    r=A.T@reaction-(M@N@acc+K@N@coord+D@N@rate-F[:,None])
    assert np.max(abs(r))/np.linalg.norm(F)<1.e-7
    if abs(ts[0])>1.e-15 or np.any(np.diff(ts)<=0):
        raise ValueError("取样应从静止初态逐时增加")
    return np.vstack(((x1-x0)[:,None]+B[:3]@N@coord,B[:3]@N@rate,np.degrees(B[3:]@N@rate),reaction*.001)).T

def columns():
    items=[("测量 1 · 位置","mm"),("测量 2 · 速度","mm/s"),("测量 2 · 角速度","°/s"),
           ("测量 3 · 约束力 I","N"),("测量 3 · 约束力矩 I","N·mm")]
    return ["时间 [s]"]+[f"{name} {xyz} [{unit}]" for name,unit in items for xyz in "XYZ"]


def main():
    parser=argparse.ArgumentParser(description="夹持连杆独立线性参照，核对 101 个时刻的运动和夹持反力")
    parser.add_argument("--write",type=Path,help="输出到指定的新表，默认只核对已有参照")
    parser.add_argument("--results",type=Path,help="可选的本地结果 CSV，独立计算每列误差")
    opts=parser.parse_args()
    folder=Path(__file__).resolve().parents[1]/"specs/015-adams-model-migration/fixtures/modal"
    ts=np.arange(101,dtype=float)*1.e-5
    table=np.column_stack([ts,solve_fixed(folder/"beam.mtx",ts)])
    if opts.write:
        with opts.write.open("x",encoding="utf-8-sig",newline="") as f:
            writer=csv.writer(f)
            writer.writerow(columns())
            writer.writerows([[f"{x:.14g}" for x in line] for line in table])
    sample=opts.write or folder/"linear.csv"
    with sample.open(encoding="utf-8-sig",newline="") as f:
        reader=csv.reader(f)
        if next(reader)!=columns():
            raise ValueError("缺少预期列或单位不符")
        present=np.array(list(reader),dtype=float)
    np.testing.assert_allclose(present,table,rtol=1.e-8,atol=2.e-8)
    if opts.results:
        with opts.results.open(encoding="utf-8-sig",newline="") as f:
            reader=csv.reader(f)
            headers=next(reader)
            if len(headers)!=len(set(headers)):
                raise ValueError("对照表列名重复")
            actual=np.array(list(reader),dtype=float)[:,[headers.index(k) for k in columns()]]
        np.testing.assert_allclose(actual[:,0],ts,rtol=0,atol=1.e-12)
        diff=actual[:,1:]-table[:,1:]
        rel=np.sqrt(np.trapezoid(diff**2,ts,axis=0)/np.trapezoid(table[:,1:]**2,ts,axis=0))
        for k,ratio in enumerate(rel,1):
            print(columns()[k],f"归一化均方根 {100*ratio:.6g}%",f"最大绝对差 {max(abs(diff[:,k-1])):.7g}")
        if (np.max(abs(diff[:,:3]))>=1.e-4 or not np.all(rel[3:9]<.002)
                or not np.all(rel[9:]<.005)):
            raise SystemExit("有分量超出位置、速度或反力容差")
    print("固定端小变形参照通过，101 个时刻，15 个分量。")


if __name__=="__main__":
    main()
