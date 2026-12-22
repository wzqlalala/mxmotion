"""落震台架的示例实体。用可视化几何表达机构，台架的教学惯性单独给定。"""
from pathlib import Path
from math import sin,cos,pi
import hashlib
import tempfile
import make_trial_models as models
from make_trial_models import box,cyl,ring,subtract,xyz,X,Y,Z
from OCP.BRepBuilderAPI import BRepBuilderAPI_MakePolygon,BRepBuilderAPI_MakeFace
from OCP.BRepPrimAPI import BRepPrimAPI_MakeRevol
from OCP.gp import gp_Pnt,gp_Dir,gp_Ax1
from OCP.BRepGProp import BRepGProp
from OCP.GProp import GProp_GProps

steel=(175,189,198)
frame=(65,92,119)
paint=(116,143,161)
dark=(67,80,93)
machined=(201,209,212)
brass=(203,146,65)
tread=(58,66,73)
white=(215,219,213)
Z_WHEEL=165.

def turned(axis,origin,profile):
    polygon=BRepBuilderAPI_MakePolygon()
    for radius,axial in profile:
        pt=[origin[i]+axis[i]*axial for i in range(3)]
        pt[0]+=radius
        polygon.Add(gp_Pnt(*pt))
    polygon.Close()
    face=BRepBuilderAPI_MakeFace(polygon.Wire()).Face()
    return BRepPrimAPI_MakeRevol(face,gp_Ax1(gp_Pnt(*origin),gp_Dir(*axis)),2*pi).Shape()

def build_rig(document,dest):
    d=document["motionData"]
    items=[]
    def add(body,label,shape,color):
        items.append((body,label,shape,color))
    def plat(name,w,h,z,depth,holes,color):
        part=box((-w/2,-h/2,z),(w,h,depth))
        if holes:
            part=subtract(part,*(cyl((i*267,0,z-2),Z,38,depth+4) for i in (-1,1)))
        add(2,name,part,color)
    # 两根导柱穿过配重横梁的导套，固定平台上表面为零高。
    base=box((-350,-350,-60),(700,700,60))
    add(1,"承载台板",subtract(base,*(cyl((x,y,-62),Z,13,64) for x in (-291,291) for y in (-292,292))),frame)
    for sign,side in [(-1,'左'),(1,'右')]:
        x=sign*267
        add(1,side+"导柱",cyl((x,0,0),Z,23,1090),steel)
        add(1,side+"柱脚",turned(Z,(x,0,0),[(23,0),(73,0),(73,14),(48,14),(37,43),(37,55),(23,55)]),paint)
        add(1,side+"止退帽",cyl((x,0,1090),Z,33,18),brass)
        for k in range(6):
            ang=k*pi/3
            add(1,f"{side}柱脚螺栓 {k+1}",cyl((x+59*cos(ang),59*sin(ang),14),Z,6,8),dark)
        add(2,side+"直线导套",ring((x,0,862),Z,23.5,38,99),dark)
        for z in (850,961):
            add(2,side+("导套上环" if z>900 else "导套下环"),ring((x,0,z),Z,23.5,42,12),brass)
    plat("滑动横梁",668,254,880,59,True,paint)
    plat("配重底板",370,289,939,17,False,frame)
    for n in range(3):
        weight=box((-174,-125,956+29*n),(348,250,29))
        cuts=[box((x,-126,962+29*n),(73,252,13)) for x in (-132,59)]
        add(2,f"配重板 {n+1}",subtract(weight,*cuts),[steel,white,steel][n])
    plat("配重压紧板",370,289,1043,14,False,frame)
    for x in (-143,143):
        for y in (-93,93):
            add(2,f"配重锁紧件 {len(items)}",cyl((x,y,1057),Z,12,11),brass)
    add(2,"上支座",cyl((0,0,856),Z,77,24),frame)
    add(2,"隔振环",ring((0,0,840),Z,16,67,16),tread)
    # 外筒下开口到轮叉上缘之间留出额定行程，内孔允许活塞向上滑移。
    barrel=turned(Z,(0,0,0),[(29,587),(52,587),(52,609),(44,614),(44,765),(52,769),(52,798),(64,798),
                              (64,811),(39,811),(39,840),(0,840),(0,835),(29,835)])
    add(3,"液压外筒",barrel,white)
    add(3,"活塞导向衬圈",ring((0,0,582),Z,26,42,5),brass)
    add(3,"下端压帽",ring((0,0,590),Z,52,54,14),dark)
    add(3,"上端箍",ring((0,0,774),Z,52,54,13),frame)
    for i in range(6):
        t=i*pi/3
        add(3,f"法兰螺栓 {i+1}",cyl((51*cos(t),51*sin(t),811),Z,6,7),dark)
    add(3,"充气接头座",cyl((42,0,726),X,12,21),steel)
    add(3,"充气阀帽",cyl((63,0,726),X,8,17),brass)
    add(4,"活塞杆",cyl((0,0,340),Z,25.5,250),machined)
    add(4,"杆端台肩",cyl((0,0,334),Z,36,6),brass)
    add(4,"叉头横梁",box((-29,-79,314),(58,158,20)),paint)
    for sign,side in [(-1,"外"),(1,"内")]:
        y=sign*68
        fork=box((-24,y-11,Z_WHEEL),(48,22,314-Z_WHEEL))
        hole=cyl((0,y-13,Z_WHEEL),Y,17,26)
        # 轮轴下半圆耳及上部叉臂为一体。
        from make_trial_models import fuse
        fork=subtract(fuse(fork,cyl((0,y-11,Z_WHEEL),Y,24,22)),hole,
                      box((-10,y-13,226),(20,26,56)))
        add(4,side+"侧轮叉",fork,paint)
        add(4,side+"侧轴帽",cyl((0,sign*79,Z_WHEEL),(0,sign,0),22,8),brass)
    add(4,"轮轴",cyl((0,-79,Z_WHEEL),Y,17,158),dark)
    hub=(0,0,Z_WHEEL)
    tire=[(71,-38),(79,-44),(96,-48),(108,-46),(120,-41),(129,-34),(133,-27),(135,-21),
          (135,-14),(130,-13),(130,-10),(135,-9),(135,-2),(130,-1),(130,1),(135,2),(135,9),
          (130,10),(130,13),(135,14),(135,21),(133,27),(129,34),(120,41),(108,46),(96,48),(79,44),(71,38)]
    add(4,"机轮外胎",turned(Y,hub,tire),tread)
    add(4,"轮辋",turned(Y,hub,[(61,-44),(74,-44),(74,-40),(71,-38),(71,38),(74,40),(74,44),
                                (61,44),(61,32),(56,27),(56,-27),(61,-32)]),steel)
    rim=ring((0,-24,Z_WHEEL),Y,26,56,48)
    add(4,"轮毂腹板",subtract(rim,*(cyl((42*cos(a*pi/4),-25,Z_WHEEL+42*sin(a*pi/4)),Y,9,50) for a in range(8))),white)
    add(4,"轮毂轴承",ring((0,-50,Z_WHEEL),Y,17,26,100),dark)
    # 额定行程处内杆顶端与上盖间隙、下导圈与杆端台肩间隙均须为正。
    s=document['aircraftStruts'][0]['settings']['parameters']['maxStroke_m']*1000
    assert 835-590>s and 582-340>s
    # 写出每个实体的装配实例号和受力体绑定。
    old=models.folder
    with tempfile.TemporaryDirectory(prefix="rig_") as temp:
        try:
            models.folder=Path(temp)
            table=models.exchange('landing-rig.step',items)
            step=(models.folder/table["stepFile"]).read_bytes()
        finally:models.folder=old
    table.update(version=1,stepFile=dest.name,sha256=hashlib.sha256(step).hexdigest())
    for part,(_,_,shape,_) in zip(table['parts'],items):
        props=GProp_GProps()
        BRepGProp.VolumeProperties_s(shape,props)
        assert props.Mass()>0
        pt=props.CentreOfMass()
        part.update(volumeMm3=round(props.Mass(),6),centroidMm=xyz(pt.X(),pt.Y(),pt.Z()))
    for body in d['bodies']:
        indexes=[i for i,item in enumerate(items,1) if item[0]==body["id"]]
        body.update(geoEntityIds=indexes,geoEntityNames=[items[i-1][1] for i in indexes])
    document['geometryExchange']=table
    dest.write_bytes(step)
    # 只允许垂向相对位移，轮地用等半径解析接触，避免轮辋、轮叉参与接地。
    contact=d['contacts'][0]
    for name in ['contactCurve','forceExponent','penetrationDepth','materialDamping','materialPreset','restitution',
                 'useConvexHullAction','useConvexHullBase']:
        contact.pop(name,None)
    contact.update(name="机轮与台面垂直接触",stiffness=360.,frictionEnabled=False,
                   analyticContact=dict(actionShape=dict(kind="Sphere",center=xyz(*hub),radius=135.),
                                        baseShape=dict(kind="Box",center=xyz(0,0,-30),size=xyz(700,700,60)),
                                        tangentialStiffness=0.,normalDampingRate=18.,tangentialDampingRate=0.,collisionMargin=.01))
    print('CAD',len(items),'parts',len(step),'bytes')
