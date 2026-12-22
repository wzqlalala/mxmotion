"""生成试用模型的解析实体与结构化网格。使用 Python 3.12、cadquery-ocp、numpy。"""
import json
import re
import math
import sys
from pathlib import Path
import numpy as np
from OCP.gp import gp_Pnt, gp_Ax2, gp_Dir, gp_Ax1, gp_Trsf, gp_Vec
from OCP.BRepPrimAPI import BRepPrimAPI_MakeBox, BRepPrimAPI_MakeCylinder, BRepPrimAPI_MakeTorus
from OCP.BRepAlgoAPI import BRepAlgoAPI_Cut, BRepAlgoAPI_Fuse
from OCP.BRepBuilderAPI import BRepBuilderAPI_Transform
from OCP.BRepCheck import BRepCheck_Analyzer
from OCP.BRepGProp import BRepGProp
from OCP.GProp import GProp_GProps
from OCP.TopExp import TopExp_Explorer
from OCP.TopAbs import TopAbs_SOLID
from OCP.TopoDS import TopoDS_Compound
from OCP.BRep import BRep_Builder
from OCP.STEPControl import STEPControl_Writer, STEPControl_AsIs
from OCP.IFSelect import IFSelect_RetDone

folder=Path(__file__).resolve().parents[2]/"docs/examples/measurement"
X,Y,Z=(1,0,0),(0,1,0),(0,0,1)
def load(name):
    return json.loads((folder/name).read_text(encoding="utf-8-sig"))
def dump(name,val):
    (folder/name).write_text(json.dumps(val,ensure_ascii=False,indent=2,allow_nan=False)+"\n",encoding="utf-8")
def xyz(x=0,y=0,z=0):
    return dict(x=round(x,12),y=round(y,12),z=round(z,12))
def box(p,size):
    return BRepPrimAPI_MakeBox(gp_Pnt(*p),*size).Shape()
def cyl(p,axis,r,h):
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(*p),gp_Dir(*axis)),r,h).Shape()
def ring(p,axis,ri,ro,h):
    return subtract(cyl(p,axis,ro,h),cyl(tuple(np.array(p)-.5*np.array(axis)),axis,ri,h+1))
def rotate(shape,origin,axis,angle):
    t=gp_Trsf();t.SetRotation(gp_Ax1(gp_Pnt(*origin),gp_Dir(*axis)),math.radians(angle))
    return BRepBuilderAPI_Transform(shape,t,True).Shape()
def fuse(*parts):
    x=parts[0]
    for p in parts[1:]:
        op=BRepAlgoAPI_Fuse(x,p);op.SimplifyResult()
        assert op.IsDone()
        x=op.Shape()
    return x
def subtract(shape,*tools):
    x=shape
    for p in tools:
        op=BRepAlgoAPI_Cut(x,p);op.SimplifyResult()
        assert op.IsDone()
        x=op.Shape()
    return x

def exchange(name,items):
    compound=TopoDS_Compound()
    b=BRep_Builder();b.MakeCompound(compound)
    parts,by_body=[],{}
    for number,(owner,label,shape,color) in enumerate(items,1):
        assert BRepCheck_Analyzer(shape).IsValid(),label
        explorer=TopExp_Explorer(shape,TopAbs_SOLID)
        assert explorer.More(),label
        b.Add(compound,explorer.Current())
        explorer.Next()
        assert not explorer.More(),label+" 内有多个分离实体"
        parts.append(dict(partId=number,name=label,occurrence=str(number),color=list(color),
                          sourcePose=[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]))
        if owner is not None:by_body.setdefault(owner,[]).append(number)
    # 先在脚本的 ASCII 临时路径写 STEP，避免不同版本对宽字符支持不一致。
    path=folder/name
    tmp=path.with_suffix(".writing.step")
    writer=STEPControl_Writer()
    assert writer.Transfer(compound,STEPControl_AsIs)==IFSelect_RetDone
    assert writer.Write(str(tmp))==IFSelect_RetDone
    # 同一进程连续导出多个模型时，装配实例号可能从上一文件接续。
    ids=re.findall(rb"NEXT_ASSEMBLY_USAGE_OCCURRENCE\s*\(\s*'([^']+)'",tmp.read_bytes())
    if ids:
        assert len(ids)==len(parts) and len(set(ids))==len(ids),name+" 实例号与零件不匹配"
        for part,occ in zip(parts,ids):
            part["occurrence"]=occ.decode("ascii")
    tmp.replace(path)
    return {"stepFile":name,"parts":parts,"instanceOrder":"step",
            "bindings":[dict(bodyId=k,partIds=v) for k,v in by_body.items()]}
def rigid(id,name,shape,density=7.85e-6,fixed=False):
    props=GProp_GProps()
    BRepGProp.VolumeProperties_s(shape,props)
    c=props.CentreOfMass()
    t=props.MatrixOfInertia()
    return dict(id=id,name=name,enabled=True,isFixed=fixed,isCustomMassProps=True,
                mass=props.Mass()*density,centerOfMass=xyz(c.X(),c.Y(),c.Z()),inertiaConvention="tensor",
                inertia=[t.Value(i,j)*density for i,j in ((1,1),(2,2),(3,3),(1,2),(1,3),(2,3))])
def joint(id,name,i,j,origin,axis,kind="Revolute"):
    return dict(id=id,name=name,enabled=True,jointType=kind,actionBodyId=i,baseBodyId=j,
                origin=xyz(*origin),axis=xyz(*axis))
def drive(id,name,j,expr,kind="Rotation"):
    return dict(id=id,name=name,enabled=True,targetJointId=j,targetType="Joint",motionType=kind,
                controlMode="Position",expression=expr)
def add_entry(id,entry):
    entries=load("练习目录.json")
    assert len(entries)>=id-1
    if len(entries)==id-1: entries.append(entry)
    else:entries[id-1]=entry
    dump("练习目录.json",entries)

def shaft_mesh(length,radius,sections=14,around=16):
    pts=[];tets=[]
    for x in np.linspace(0,length,sections+1):
        pts.append((float(x),0,0))
        for k in range(around):
            phi=math.tau*k/around
            pts.append((float(x),math.cos(phi)*radius,math.sin(phi)*radius))
    for i in range(sections):
        for k in range(around):
            o=i*(around+1)
            a,b,c=sorted([o,o+1+k,o+1+(k+1)%around])
            d,e,f=(v+around+1 for v in (a,b,c))
            # 三角柱按固定顶点序拆分，保证共享四边面两侧对角线一致。
            for cell in [[a,b,c,f],[a,b,e,f],[a,d,e,f]]:
                p=np.array([pts[j] for j in cell])
                if np.linalg.det(p[1:]-p[0])<0: cell[0],cell[1]=cell[1],cell[0]
                tets.append(cell)
    return dict(nodes=[xyz(*p) for p in pts],tetrahedra=tets)

def sleeves():
    seat=fuse(box((-21,-34,-44),(43,68,8)),box((-15,-19,-38),(15,38,38)),
              cyl((-15,0,0),X,19,15),cyl((-18,0,0),X,13,3))
    seat=subtract(seat,cyl((-19,0,0),X,8,20),
                  *[cyl((x,y,-46),Z,3,13) for x in (-13,14) for y in (-26,26)])
    shaft=cyl((0,0,0),X,8,112)
    def sleeve(x,h,ri,ro,end,y,ang):
        hub=fuse(cyl((x,0,0),X,ro,h),cyl((end,0,0),X,ro+4,10),
                 box((end,0,-7.5),(10,y,15)),cyl((end-2,y,0),X,10,14))
        holes=[cyl((end-3,y,0),X,4,16),cyl((x-2,0,0),X,ri,h+4)]
        for u in [ro+12,y-17]:
            holes.append(cyl((end-1,u,0),X,3.4,12))
        return rotate(subtract(hub,*holes),(0,0,0),X,ang)
    inner=sleeve(22,82,8.15,11.5,91,66,31)
    outer=sleeve(32,51,11.7,15.8,35,80,140)
    # 轴套总成为三个互相独立的零件，几何尺寸与柔性轴网格同源。
    shapes=[seat,shaft,inner,outer]
    names=["固定轴座","柔性芯轴 C","内套摆臂 A","外套摆臂 B"]
    colors=[(93,112,129),(190,198,203),(206,130,49),(49,125,174)]
    d=load("beam-0.motion.json")
    d["geometryExchange"]=exchange("sleeves.step",[(i,names[i],shape,colors[i]) for i,shape in enumerate(shapes)])
    d["preview"]={"projection":"ISO1"}
    m=d["motionData"]
    m["bodies"]=[rigid(i,names[i],shape,fixed=i==0) for i,shape in enumerate(shapes)]
    m["joints"]=[joint(0,"轴座固定",1,0,(0,0,0),X,"Fixed"),
                 joint(1,"内套转轴",2,1,(64,0,0),X),
                 joint(2,"外套转轴",3,1,(64,0,0),X)]
    m["drives"]=[drive(0,"内套转角",1,"step(t,0[s],0[deg],0.16[s],25[deg])"),
                  drive(1,"外套转角",2,"step(t,0[s],0[deg],0.16[s],-18[deg])")]
    flex=m["autoFlexBodies"][0]
    flex.update(mesh=shaft_mesh(112,8),name="芯轴柔性接口",interfaceMode="Independent",
                modeCount=6,freqCutoff=0,modalDampingRatio=.02,dampingType=1)
    for k in ("attachGroups","interfaceJointGroups","attachPoints","attachPointPositions"):flex.pop(k,None)
    m["scenarios"][0].update(gravity=xyz(0,0,-9810),name="同轴双摆臂",stepSize=.002,endTime=.2)
    dump("sleeves.motion.json",d)
    add_entry(18,dict(title="18  双层轴套共用接口",group="柔性体",model="sleeves.motion.json",
        feature="共点识别与两副独立反力",files=["sleeves.step"],manual="16.6",
        steps="打开双摆臂，在柔性体接口分组中查看芯轴 C 的连接。保持自动识别，求解后分别查看内、外套转角与反力。",
        expected="根部固定副独占一组，内外两个旋转副共用第二组。两个摆臂的目标角度分别为 25° 和 −18°，反力分开输出。"))

if __name__=="__main__":
    {"sleeves":sleeves}[sys.argv[1]]()
