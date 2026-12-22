"""工程示意装配。所有尺寸为 mm，绳中心线及受力由产品按当前姿态生成。"""
from inspect_step import *
from OCP.gp import gp_Pnt,gp_Dir,gp_Ax2,gp_Trsf
from OCP.BRep import BRep_Builder
from OCP.BRepBuilderAPI import BRepBuilderAPI_MakeFace,BRepBuilderAPI_MakePolygon,BRepBuilderAPI_Transform
from OCP.BRepPrimAPI import BRepPrimAPI_MakeBox,BRepPrimAPI_MakeCylinder,BRepPrimAPI_MakePrism
from OCP.BRepAlgoAPI import BRepAlgoAPI_Cut,BRepAlgoAPI_Fuse
from OCP.BRepBndLib import BRepBndLib
from OCP.Bnd import Bnd_Box
from OCP.TopoDS import TopoDS_Compound
from OCP.gp import gp_Vec
from OCP.IFSelect import IFSelect_RetDone
from OCP.STEPControl import STEPControl_Writer, STEPControl_AsIs
import math, tempfile
X,Y,Z=np.eye(3)
GRAY=(116,136,152); DARK=(54,71,86); SILVER=(186,199,207)
BLUE=(45,107,147); AZURE=(52,136,179); ORANGE=(235,129,38); YELLOW=(239,173,45)
TEAL=(36,125,132); RUBBER=(51,58,64); RED=(184,57,42)
def xyz(v):
    return dict(zip('xyz',map(float,v)))
def cyl(p,d,r,h):
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(*p),gp_Dir(*d)),r,h).Shape()
def rod(a,b,r):
    v=np.subtract(b,a)
    return cyl(a,v,r,float(np.linalg.norm(v)))
def box(p,d):
    return BRepPrimAPI_MakeBox(gp_Pnt(*p),*map(float,d)).Shape()
def boolean(op,s,*args):
    for t in args:
        o=op(s,t)
        if not o.IsDone(): raise ValueError('几何构造失败')
        s=o.Shape()
    return s
def cut(s,*args):return boolean(BRepAlgoAPI_Cut,s,*args)
def union(s,*args):return boolean(BRepAlgoAPI_Fuse,s,*args)
def pipe(p,d,ri,ro,h):
    return cut(cyl(p,d,ro,h),cyl(p-np.asarray(d),d,ri,h+2))
def plate(x0,y0,z0,l,w,h,b=12):
    p=BRepBuilderAPI_MakePolygon()
    for x,y in [(b,0),(l-b,0),(l,b),(l,w-b),(l-b,w),(b,w),(0,w-b),(0,b)]:
        p.Add(gp_Pnt(x0+x,y0+y,z0))
    p.Close()
    return BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(p.Wire()).Face(),gp_Vec(0,0,h)).Shape()
def mass(s):
    q=GProp_GProps();BRepGProp.VolumeProperties_s(s,q);return q
def validate(s,label):
    if not BRepCheck_Analyzer(s).IsValid() or not mass(s).Mass()>1e-6:raise ValueError(label)
def transform(s,M,t):
    tr=gp_Trsf();tr.SetValues(*np.column_stack([M,t]).flatten())
    return BRepBuilderAPI_Transform(s,tr,True).Shape()
class Assembly:
    def __init__(self):self.parts=[]
    def push(self,b,tag,s,c=GRAY):
        solids=list(each(s,TopAbs_SOLID))
        if len(solids)!=1:raise ValueError((tag,len(solids)))
        validate(solids[0],tag)
        self.parts.append((b,tag,solids[0],c))
    def save(self,path):
        path.parent.mkdir(exist_ok=True,parents=True)
        builder=BRep_Builder()
        out=TopoDS_Compound();builder.MakeCompound(out)
        entries=[];links={}
        for i,(owner,name,s,c) in enumerate(self.parts,1):
            q=mass(s)
            builder.Add(out,s)
            links.setdefault(owner,[]).append(i)
            entries.append(dict(partId=i,name=name,occurrence=str(i),color=c,centroidMm=xyz(q.CentreOfMass().Coord()),volumeMm3=round(q.Mass(),6),
                       sourcePose=[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]))
        with tempfile.TemporaryDirectory() as tmp:
            fp=Path(tmp)/'assembly.step'
            writer=STEPControl_Writer()
            if writer.Transfer(out,STEPControl_AsIs)!=IFSelect_RetDone or writer.Write(str(fp))!=IFSelect_RetDone:raise IOError(path)
            reopened=list(each(shape(fp),TopAbs_SOLID))
            if len(reopened)!=len(self.parts):raise ValueError(len(reopened))
            for s,e in zip(reopened,entries):
                validate(s,e['name'])
                q=mass(s)
                if abs(q.Mass()-e['volumeMm3'])>max(.002,1e-6*q.Mass()) or np.linalg.norm(np.subtract(q.CentreOfMass().Coord(),list(e['centroidMm'].values())))>1e-4:raise ValueError('实体交换不一致 '+e['name'])
            shutil.copy2(fp,path)
        data=dict(version=1,stepFile=path.name,sha256=sha(path),parts=entries,instanceOrder='step',upAxis='Z',bindings=[dict(bodyId=k,partIds=v)for k,v in links.items()])
        return data
def wheel(a,b,p,name,r=110,bright=YELLOW):
    # 节圆半径 r，槽底位于 r-4。两侧挡边、减重轮辐和轴套。
    p=np.asarray(p,dtype=float)
    disk=pipe(p-22*Y,Y,19,r-4,44)
    for h in np.arange(6)*math.pi/3:
        disk=cut(disk,cyl(p+(.59*r)*(math.cos(h)*X+math.sin(h)*Z)-24*Y,Y,.175*r,48))
    a.push(b,name+'轮芯',disk,bright)
    for i in [-1,1]:
        a.push(b,name+('外挡圈' if i==-1 else '内挡圈'),pipe(p+(6 if i>0 else -16)*Y,Y,r-4,r+10,10),bright)
        a.push(b,name+('外轴套' if i==-1 else '内轴套'),pipe(p+(22 if i>0 else -33)*Y,Y,19,36,11),DARK)
    a.push(b,name+'衬套',pipe(p-33*Y,Y,15,19,66),SILVER)
R=110.;H=2880.;EYE=1220.;FEED=-1360.
def rig(double=False,rotate=False):
    a=Assembly()
    p=a.push
    # 开口式双柱台架，沿 Y 方向留出绳轮和配重运动空间。
    for x,side in [(-1580,'左'),(960,'右')]:
        p(0,side+'支脚',plate(x-185,-580,0,370,1160,48,42),DARK)
        p(0,side+'立柱',box((x-80,126,48),(160,150,3030)),BLUE)
        p(0,side+'斜撑',cut(rod((x,-510,19),(x,172,899),36),box((x-90,-581,-120),(180,850,168)),box((x-90,126,48),(180,153,950))),GRAY)
        for y in [-480,480]:
            for d in (-125,125):p(0,side+'底脚螺栓',cyl((x+d,y,48),Z,22,26),SILVER)
    p(0,'承重横梁',box((-1710,118,3078),(2810,166,180)),BLUE)
    for z in (3078,3230):p(0,'横梁前翼板',box((-1710,77,z),(2810,41,28)),AZURE)
    p(0,'横向拉梁',box((-1500,163,135),(2380,78,100)),GRAY)
    for x in [-1292,670]:
        bar=rod((x,201,3160),((-1560 if x<0 else 924),201,2710),35)
        p(0,'上梁加强斜杆',cut(bar,box((-1710,118,3078),(2810,166,180)),box(((-1660 if x<0 else 880),126,48),(160,150,3030))),BLUE)
    win=np.array([FEED,0.,H])
    p(0,'卷扬支板',box((FEED-98,118,H-95),(198,42,293)),DARK)
    p(0,'卷筒工作面',pipe(win-75*Y,Y,33,106,150),BLUE)
    for i in (-1,1):p(0,'卷筒挡盘',pipe(win+(75 if i>0 else -88)*Y,Y,33,133,13),AZURE)
    p(0,'卷筒主轴',cyl(win-130*Y,Y,33,248),SILVER)
    p(0,'卷扬减速机',cyl(win-205*Y,Y,88,75),DARK)
    p(0,'卷扬电机',cyl(win-364*Y,Y,70,159),TEAL)
    for k in range(4):p(0,'电机散热片',pipe(win-(224+31*k)*Y,Y,70,76,8),TEAL)
    p(0,'制动端盖',cyl(win-378*Y,Y,53,14),SILVER)
    tx=-2*R if double else -R
    ctr=np.array([tx,0.,H])
    wheel(a,2 if rotate else 0,ctr,'定滑轮')
    p(0,'上轮销轴',cyl(ctr-63*Y,Y,15,179),DARK)
    for y in [-55,35]:
        p(0,'上轮耳板',cut(box((tx-38,y,H-46),(76,20,304)),cyl(ctr+(y-1)*Y,Y,15,22)),GRAY)
    p(0,'上轮横担',box((tx-94,-62,H+258),(188,180,85)),DARK)
    if double:
        p(0,'绳尾锚固耳板',box((R-30,-32,H+23),(60,63,260)),BLUE)
        p(0,'固定绳夹',cyl((R,0,H),Z,18,23),SILVER)
        p(0,'固定端承座',box((R-75,-40,H+283),(150,117,75)),DARK)
        wheel(a,3 if rotate else 1,(0,0,EYE),'动滑轮',bright=ORANGE)
        for x in (-386,386):
            p(0,'滑轮组导杆',cyl((x,-148,272),Z,17,2806),SILVER)
            p(0,'导杆底座',box((x-45,-194,218),(90,357,54)),DARK)
            p(0,'导杆顶座',box((x-45,-194,3078),(90,271,54)),DARK)
            p(1,'配重导向套',pipe(np.array([x,-148.,765]),Z,17.5,32,170),BLUE)
            p(1,'导套夹板',cut(box(((320 if x>0 else -366),-177,797),(46,58,106)),cyl((x,-148,790),Z,32,120)),DARK)
        p(1,'动轮轴',cyl((0,-75,EYE),Y,15,150),SILVER)
        for y in [-63,41]:
            p(1,'动轮耳板',cut(box((-46,y,1054),(92,22,216)),cyl((0,y-1,EYE),Y,15,24)),DARK)
        p(1,'动轮底座',box((-130,-92,1024),(260,184,30)),SILVER)
    else:
        for y in [-50,25]:
            p(1,'起吊耳板',cut(box((-44,y,1024),(88,25,241)),cyl((0,y-1,EYE),Y,17,27)),BLUE)
        p(1,'吊耳轴',cyl((0,-64,EYE),Y,17,128),SILVER)
        p(1,'楔形绳套',pipe(np.array([0,-14,EYE]),Y,17,33,28),DARK)
    # 配重按吊具总质量输入，不从实体钢密度推算。
    p(1,'配重下座',plate(-320,-230,614,640,460,38,28),DARK)
    for i in range(4):
        p(1,'配重模块'+str(i+1),plate(-294,-208,652+i*82,588,416,82,26),ORANGE if i%2==0 else YELLOW)
    p(1,'吊具压板',plate(-320,-230,980,640,460,44,28),DARK)
    for x in [-268,268]:
        for y in [-219,219]:
            p(1,'拉杆',cyl((x,y,652),Z,9,328),SILVER)
            p(1,'锁紧螺母',cyl((x,y,1024),Z,14,18),SILVER)
    return a

if __name__=='__main__':
    for double in (False,True):
        folder=CASE/('02_二倍率滑轮组'if double else '01_单滑轮吊挂')
        name='双轮导向台架' if double else '单轮吊挂台架'
        path=folder/(name+'.step')
        d=rig(double).save(path)
        write(WORK/(name+'.json'),d)
        print(path,len(d['parts']))
