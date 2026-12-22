"""线缆练习台架。按安装姿态构造 STEP，质量来自各运动体的实体体积。

Python 3.12，cadquery-ocp，numpy。在命令行传练习库目录，目录中应已有 01 至 23 项。
"""
import math
import shutil
import sys
from pathlib import Path

import numpy as np
from OCP.BRep import BRep_Builder
from OCP.BRepAlgoAPI import BRepAlgoAPI_Common
from OCP.BRepGProp import BRepGProp
from OCP.GProp import GProp_GProps
from OCP.TopoDS import TopoDS_Compound

import make_trial_models as geo
from make_trial_models import X, Y, Z, box, cyl, ring, rotate, subtract, fuse, xyz, drive, joint

DARK=(70,82,94)
AL=(175,189,200)
STEEL=(116,135,151)
BLUE=(53,111,161)
BRONZE=(191,135,68)
BLACK=(56,62,68)
TEAL=(49,136,138)

def volume(s):
    gp=GProp_GProps()
    BRepGProp.VolumeProperties_s(s,gp)
    return gp.Mass()

def step(p,v,d):return tuple(np.array(p)+d*np.array(v))
def neg(v):return tuple(-np.array(v))

def bolt(p,axis,r,length):
    """头部底面位于 p，轴指向螺钉头，公称半径 r。"""
    shank=cyl(step(p,axis,-length),axis,r,length)
    head=cyl(p,axis,1.72*r,1.35*r)
    key=cyl(step(p,axis,.58*r),axis,.8*r,r)
    return subtract(fuse(shank,head),key)

class Bench:
    def __init__(self,identifier,title,name,total,dt):
        self.id=identifier
        self.title=title
        self.stem=name
        self.items=[]
        self.bodies={}
        self.data=dict(joints=[],drives=[],scenarios=[dict(id=0,name=title,analysisType="Dynamic",
            enabled=True,gravity=xyz(),endTime=total,stepSize=dt,linearizedSubsteps=1,
            integratorMaxIters=50,integratorTol=1.e-7,integratorType="EULER_IMPLICIT_LINEARIZED",
            solverType="SPARSE_QR",usePreset=False)])

    def part(self,owner,label,solid,color):
        self.items.append((owner,label,solid,color))

    def body(self,b,name,fixed=False,density=2.70e-6):
        self.bodies[b]=(name,fixed,density)

    def slide(self,id,label,moving,point,axis,expression):
        self.data["joints"].append(joint(id,label,moving,0,point,axis,"Translational"))
        self.data["drives"].append(drive(id,label+"位移",id,expression,"Translation"))

    def write(self,feature,steps,expected):
        step_name=self.stem+".step"
        assembly=geo.exchange(step_name,self.items)
        for p,item in zip(assembly['parts'],self.items):
            body=geo.rigid(0,"",item[2],density=1)
            p.update(volumeMm3=round(body["mass"],8),centroidMm=body["centerOfMass"])
        bodies=[]
        sets={}
        for bid,(name,fixed,density) in self.bodies.items():
            compound=TopoDS_Compound()
            builder=BRep_Builder()
            builder.MakeCompound(compound)
            for owner,_,solid,_color in self.items:
                if owner==bid:builder.Add(compound,solid)
            body=geo.rigid(bid,name,compound,fixed=fixed,density=density)
            body["geoEntityIds"]=[i+1 for i,t in enumerate(self.items) if t[0]==bid]
            assert body["mass"]>0 and all(x>0 for x in body["inertia"][:3])
            bodies.append(body)
            sets[bid]=compound
        for i,a in sets.items():
            for j,b in sets.items():
                if i>=j:continue
                op=BRepAlgoAPI_Common(a,b)
                assert op.IsDone() and abs(volume(op.Shape()))<1.e-5, (i,j,volume(op.Shape()))
        self.data["bodies"]=bodies
        model=self.stem+".motion.json"
        geo.dump(model,dict(formatVersion=1,description=self.title,geometryExchange=assembly,motionData=self.data))
        files=[step_name]
        if self.id==25:
            profile="press-jacket-46.mxsection.json"
            source=Path(__file__).resolve().parents[2]/"docs"/"examples"/"measurement"/profile
            if source.resolve()!=(geo.folder/profile).resolve():
                shutil.copy2(source,geo.folder/profile)
            files.append(profile)
        geo.add_entry(self.id,dict(title=f"{self.id}  {self.title}",group="线缆与拉索",feature=feature,
            viewDirection={24:[-.32,1,-.53],25:[-.2,1,-.3],26:[-.19,1,-.12]}[self.id],
            page="连接与力元",model=model,files=files,manual="16.6.12",steps=steps,expected=expected))
        print(self.stem,len(self.items),"个零件",len(bodies),"个运动体")

def base(g,length):
    plate=box((-46,-34,-10),(length+92,68,10))
    for y in (-25,25):
        for x in (-36,length+36):
            plate=subtract(plate,cyl((x,y,-11),Z,2.6,12),cyl((x,y,-4),Z,4.2,5))
    for side in (1,-1):
        plate=subtract(plate,box((-20,side*26-1.5,-1),(length+40,3,2)))
    g.part(0,"带沉孔底板",plate,DARK)

def arch():
    length=144
    h=24
    z=38
    g=Bench(24,"扁平排线随滑台弯曲","ribbon-slide",.24,.001)
    g.body(0,"底板与固定压板",True)
    g.body(1,"活动压板与滑座")
    base(g,length)
    for yi,label in ((-15,"前"),(15,"后")):
        g.part(0,label+"导轨",box((102,yi-4,0),(80,8,5)),STEEL)
    for side,b,x,label in ((-1,0,0,"固定"),(1,1,length,"活动")):
        # 两端夹口切线与安装曲线一致。端点位于夹口平面，Y 轴沿排线宽度。
        root=(x,0,z)
        theta=side*math.degrees(math.atan(math.pi*h/length))
        def tilt(shape):return rotate(shape,root,Y,theta)
        def local(a,y,w):
            return (x+a*side,y,z+w)
        xc=x+side*11*math.cos(math.radians(theta))
        zc=z-11*math.sin(abs(math.radians(theta)))
        part_x=x-22 if side<0 else x
        shoe=box((xc-14,-21,5 if b else 0),(28,42,6 if b else 11))
        g.part(b,label+"座板",shoe,BLUE if b else STEEL)
        for sign in (-1,1):
            y=sign*15.5
            cheek=fuse(box((xc-7,y-3,11),(14,6,zc-11)),cyl((xc,y-3,zc),Y,7,6))
            cheek=subtract(cheek,cyl((xc,y-4,zc),Y,3,8))
            g.part(b,label+("后" if sign>0 else "前")+"耳板",cheek,AL)
        jaw=box((part_x,-12,z-8.8),(22,24,17.6))
        jaw=subtract(jaw,box((part_x-1,-8,z-.8),(24,16,1.6)))
        for yy in (-10.,10.):
            bore=cyl(local(6,yy,-10),Z,1.2,20)
            jaw=subtract(jaw,bore)
            g.part(b,label+"压紧螺钉 "+str(yy),tilt(bolt(local(6,yy,8.8),Z,1.,16)),BLACK)
        # 对称两侧的短轴不穿过线带通道。
        for sign in (-1,1):
            axis=(0,sign,0)
            p=(xc,sign*9.2,zc)
            jaw=subtract(jaw,cyl(local(11,sign*9,0),axis,3,5))
            g.part(b,label+"定位轴 "+str(sign),cyl(p,axis,2.95,10),BRONZE)
        g.part(b,label+"夹口",tilt(jaw),STEEL if not b else TEAL)
    g.slide(0,"滑台进给",1,(length+10,0,8),X,"step(t,0.03[s],0[mm],0.20[s],-8[mm])")
    g.data["flexibleCables"]=[dict(id=0,name="扁平排线",enabled=True,formulation="CorotationalBeam",
        bodyIId=0,bodyJId=1,localI=xyz(0,0,z),localJ=xyz(length,0,z),
        endConditionI="Clamped",endConditionJ="Clamped",
        routeMode="Arch",archHeight=h,archDirection=xyz(*Z),
        sectionMode="Rectangular",widthY=16.,thicknessZ=1.6,sectionYDirection=xyz(*Y),
        youngModulus=1200.,density=1500.,poissonRatio=.32,
        elementCount=24,discretizationMode="CurvatureAdaptive",
        stressFreeState="Assembled",preloadForce=0.,restLengthScale=1.,
        minimumBendRadius=76.,rayleighBeta=.0015,rayleighAlpha=0.)]
    g.write("截面朝向与最小弯曲半径",
        "选中扁平排线，检查截面方向。求解后对照滑台进给量、最小半径和危险位置，导出弯曲检查表。",
        "滑台向固定端移动 8 mm。将允许半径改为 100 mm，检查安装状态的超限位置。材料与限值为练习设定。")

def contact():
    g=Bench(25,"圆线夹持与顶轮接触","cable-press",.10,.0002)
    g.body(0,"底座与两端夹持座",True)
    g.body(1,"中间卡箍",True)
    g.body(2,"升降压头")
    length,z=160,40
    base(g,length)
    # 中间卡箍的出线截面位于 x=40，留在衬套内的线段应保持直线。
    for x,b,label in ((-6,0,"首端"),(34,1,"中间"),(166,0,"尾端")):
        base_pad=box((x-10,-20,0),(20,40,6))
        post=box((x-6,-10,6),(12,20,z-6))
        cap=cyl((x-6,0,z),X,10,12)
        block=fuse(base_pad,post,cap)
        block=subtract(block,cyl((x-7,0,z),X,5,14),box((x-7,-.6,z+4),(14,1.2,8)))
        for y in (-15,15):
            block=subtract(block,cyl((x,y,-1),Z,2.1,8))
            g.part(b,label+"压板螺钉 "+str(y),bolt((x,y,6),Z,1.9,6),BLACK)
        g.part(b,label+"开口夹座",block,BLUE if b==1 else AL)
        g.part(b,label+"衬套",ring((x-6,0,z),X,2.,4.99,12),BRONZE)
    x=100.
    g.part(0,"导向座",subtract(box((x-15,-20,0),(30,40,9)),box((x-10.1,-16.1,-1),(20.2,32.2,12))),STEEL)
    g.part(2,"顶杆",box((x-10,-16,0),(20,32,14)),TEAL)
    for sign in (-1,1):
        y=sign*12.
        bearing=fuse(box((x-7,y-3,14),(14,6,13)),cyl((x,y-3,27),Y,7,6))
        g.part(2,"压头耳板 "+str(sign),subtract(bearing,cyl((x,y-4,27),Y,3,8)),TEAL)
    g.part(2,"压头轴",cyl((x,-16,27),Y,3,32),BRONZE)
    g.part(2,"圆柱压头",ring((x,-8,27),Y,3,10,16),STEEL)
    g.slide(0,"压头升降",2,(x,0,7),Z,
        "step(t,0.01[s],0[mm],0.04[s],3[mm])-step(t,0.06[s],0[mm],0.09[s],3[mm])")
    g.data["flexibleCables"]=[dict(id=0,name="受压圆线",enabled=True,formulation="ANCFCable",
        bodyIId=0,bodyJId=0,localI=xyz(0,0,z),localJ=xyz(length,0,z),
        endConditionI="Clamped",endConditionJ="Clamped",
        routeMode="Waypoints",waypoints=[dict(point=xyz(40,0,z),clampMode="Clamped",bodyId=1)],
        sectionMode="Circular",outerDiameter=4.,innerDiameter=0.,
        youngModulus=450.,density=1500.,poissonRatio=.32,
        elementCount=32,discretizationMode="Uniform",
        stressFreeState="Assembled",preloadForce=0.,restLengthScale=1.,
        minimumBendRadius=45.,rayleighBeta=.0008,rayleighAlpha=0.,
        contactEnabled=True,contactBodyIds=[2],contactRadius=2.,contactStiffness=10.,
        contactDamping=.001,contactDampingDepth=.1,contactFriction=.1)]
    g.write("中间卡箍与压头接触",
        "先按原参数求解，查看接触法向力。将受压圆线改为按原长，填 158.4 mm，重新求解。在线缆检查中选择夹具间余量，逐段定位。",
        "前后两段余量分别为 −0.4 和 −1.2 mm。接触法向力峰值由 1.41 增至 4.56 N。重新打开原工程后，可取用 4.6 mm 截面单独检查外径影响。")

def capstan():
    g=Bench(26,"双导轮拉索传力","cable-capstan",.24,.001)
    g.body(0,"安装板与固定轮",True)
    g.body(1,"放绳端滑座")
    g.body(2,"收绳端滑座")
    plate=box((-54,15,-44),(228,10,188))
    for x in (-45,165):
        for z in (-35,135):
            plate=subtract(plate,cyl((x,14,z),Y,3.1,12),cyl((x,14,z),Y,5.5,5))
    plate=subtract(plate,cyl((60,14,20),Y,18,13),cyl((60,14,93),Y,26,13))
    g.part(0,"减重安装板",plate,DARK)
    wheels=[]
    for i,x in enumerate((0,120)):
        label=("左" if i==0 else "右")+"固定轮"
        wheels.append(dict(bodyId=0,center=xyz(x,0,0),axis=xyz(0,-1,0),radius=24,wrapSide=1,
                           frictionCoeff=.12,keepWrap=False))
        g.part(0,label+"轴座",ring((x,6,0),Y,6,13,9),STEEL)
        # 槽底半径 22.5，绳半径 1.5，中心线节圆半径 24。
        drum=fuse(ring((x,-6,0),Y,6,22.5,12),ring((x,-6,0),Y,22.5,28,4),
                  ring((x,2,0),Y,22.5,28,4))
        for a in range(0,360,60):
            u=x+15*math.cos(math.radians(a))
            z=15*math.sin(math.radians(a))
            drum=subtract(drum,cyl((u,-7,z),Y,4.2,14))
        g.part(0,label+"槽轮",drum,AL)
        g.part(0,label+"轴",bolt((x,-6,0),neg(Y),5.95,21),BRONZE)
        b=i+1
        u=(-24,144)[i]
        slide=("放绳" if i==0 else "收绳")
        g.part(0,slide+"端导轨",box((u-6,9,51),(12,6,83)),STEEL)
        holder=box((u-10,-6,100),(20,15,18))
        holder=subtract(holder,cyl((u,0,99),Z,1.55,21))
        for x1 in (u-6,u+6):
            holder=subtract(holder,cyl((x1,-7,109),Y,1.6,17))
            g.part(b,slide+"端螺钉 "+str(x1),bolt((x1,-6,109),neg(Y),1.5,15),BLACK)
        g.part(b,slide+"端线夹",holder,BLUE if b==1 else TEAL)
        expr=("-" if b==1 else "")+"step(t,0.02[s],0[mm],0.22[s],12[mm])"
        g.slide(i,slide+"滑座",b,(u,0,109),Z,expr)
    g.data["pulleyCables"]=[dict(id=0,name="双轮牵引索",enabled=True,
        bodyIId=1,bodyJId=2,localI=xyz(-24,0,100),localJ=xyz(144,0,100),
        tensionMode="CapstanFriction",preloadMode="PreloadForce",preloadForce=40.,initialSlack=0.,
        stiffness=20.,damping=.01,engagementWidth=.1,visualDiameter=3.,stressArea=5.,pulleys=wheels)]
    g.write("包角、分段张力与摩擦损耗",
        "对照放绳端和收绳端的位移。求解后查看三个直跨的张力与两轮摩擦损耗。将张力传递切换为等张力后重算。",
        "两个导轮固定，绳沿轮槽滑动。各包角 90°，总长约 395.4 mm。关闭摩擦时三跨张力均为 40 N。")

if __name__=="__main__":
    geo.folder=Path(sys.argv[1]).resolve()
    for generate in (arch,contact,capstan):generate()
