"""生成主版的独立六轮起落架教学装配。仅写入指定目录，单位 mm、kg、s。"""
from pathlib import Path
from math import cos, pi, sin
import hashlib
import json
import sys
import tempfile
import make_trial_models as cad
from make_trial_models import box, cyl, ring, subtract, xyz, Y, Z
from aircraft_rig import turned, paint, frame, steel, brass, white, tread, dark, machined
from OCP.BRepGProp import BRepGProp
from OCP.GProp import GProp_GProps


def build(out):
    out.mkdir(parents=True, exist_ok=True)
    items, bodies, joints = [], [], []
    def add(n, name, part, color):
        items.append((n, name, part, color))

    def link(name, kind, actor, base, p, axis):
        joints.append(dict(id=len(joints)+1, name=name, jointType=kind,
                           actionBodyId=actor, baseBodyId=base, origin=xyz(*p), axis=xyz(*axis)))

    add(1, "顶部安装梁", subtract(box((-515,-300,2880),(1030,600,85)),
        *(cyl((x,y,2878),Z,30,90) for x in (-430,430) for y in (-220,220))), frame)
    add(2, "上支座法兰", turned(Z,(0,0,0),[(0,2640),(152,2640),(152,2760),(225,2830),
                                    (268,2830),(268,2880),(0,2880)]), paint)
    for k in range(8):
        a=k*pi/4
        add(2, f"支座螺栓 {k+1}", cyl((241*cos(a),241*sin(a),2800),Z,17,30), dark)
    add(2, "外筒", turned(Z,(0,0,0),[(118,1240),(171,1240),(171,1325),(158,1350),
                 (158,2370),(176,2410),(176,2638),(118,2638)]), paint)
    add(2, "密封座", ring((0,0,1198),Z,109,165,42), frame)
    add(2, "防尘圈", ring((0,0,1183),Z,108.2,134,15), brass)
    for z in (1390,2250):
        add(2, f"外筒加强环 {z}", ring((0,0,z),Z,158,174,42), steel)
    add(3, "活塞杆", turned(Z,(0,0,0),[(74,825),(108,825),(108,2030),(117.5,2030),
                                      (117.5,2100),(74,2100)]), machined)
    add(3, "下叉肩", turned(Z,(0,0,0),[(0,785),(184,785),(184,803),(120,825),(0,825)]), paint)
    for side, y in (("左",112),("右",-168)):
        fork=subtract(box((-104,y,398),(208,56,387)),cyl((0,y-1,500),Y,63,58))
        add(3,side+"叉耳",fork,paint)
        add(3,side+"支点衬套",ring((0,y,500),Y,54,63,56),brass)
    beam=box((-1210,-98,419),(2420,196,162))
    beam=subtract(beam,*(cyl((x,-100,500),Y,54,200) for x in (-1080,0,1080)))
    beam=subtract(beam,*(cyl((x,-100,500),Y,43,200) for x in (-825,-560,-295,295,560,825)))
    add(4,"轮架主梁",beam,frame)
    link("支座安装", "Fixed", 2, 1,(0,0,2880),Z)
    link("减震支柱", "Translational", 3, 2,(0,0,2300),Z)
    link("轮架俯仰", "Revolute", 4, 3,(0,0,500),Y)
    names=["横梁","支柱外筒","支柱内筒","起落架转向架"]
    masses=[600,5600,95,180]
    for row,x in (("前",1080),("中",0),("后",-1080)):
        add(4,row+"轮轴",cyl((x,-650,500),Y,53.8,1300),steel)
        for side,sign in (("左",1),("右",-1)):
            if x:
                add(4,row+side+"轴承座",ring((x,98 if sign>0 else -205,500),Y,54,104,107),paint)
            add(4,row+side+"止推环",ring((x,205 if sign>0 else -228,500),Y,54,113,23),brass)
            label=row+side+"机轮"
            names.append(label);masses.append(85)
            n=len(names)
            hub=(x,490*sign,500)
            link(label+"轮轴","Revolute",n,4,(x,342*sign,500),Y)
            tire=[(252,-121),(280,-148),(362,-161),(405,-153),(440,-132),(457,-94)]
            # 胎冠留三圈横向排水槽，轮毂与外胎同属一个运动体。
            tire+=[(460,-77),(460,-55),(452,-54),(452,-46),(460,-45),(460,-5),
                   (452,-4),(452,4),(460,5),(460,45),(452,46),(452,54),(460,55),(460,77)]
            tire+=[(457,94),(440,132),(405,153),(362,161),(280,148),(252,121)]
            add(n,label+"外胎",turned(Y,hub,tire),tread)
            add(n,label+"轮辋",turned(Y,hub,[(196,-123),(250,-123),(251,-115),(231,-107),(231,107),
                         (251,115),(250,123),(196,123),(196,76),(184,67),(184,-67),(196,-76)]),white)
            web=ring((x,hub[1]-25,500),Y,94,184,50)
            web=subtract(web,*(cyl((x+140*cos(k*pi/4),hub[1]-27,500+140*sin(k*pi/4)),Y,27,54) for k in range(8)))
            add(n,label+"轮毂腹板",web,steel)
            add(n,label+"轮毂轴承",ring((x,hub[1]-151,500),Y,54,94,302),dark)
            add(n,label+"外端环",ring((x,hub[1]+151 if sign>0 else hub[1]-160,500),Y,54,106,9),brass)

    prev=cad.folder
    try:
        with tempfile.TemporaryDirectory(prefix="six-gear-") as tmp:
            cad.folder=Path(tmp)
            gx=cad.exchange("gear.step",items)
            raw=(cad.folder/"gear.step").read_bytes()
    finally:
        cad.folder=prev
    title="16 六轮起落架原装配"
    gx.update(version=1,stepFile=title+".step",sha256=hashlib.sha256(raw).hexdigest(),initialViewDirection=[-.46,1.,-.3])
    for meta,(_,_,shape,_) in zip(gx["parts"],items):
        p=GProp_GProps();BRepGProp.VolumeProperties_s(shape,p)
        v=p.CentreOfMass();assert p.Mass()>0
        meta.update(centroidMm=xyz(v.X(),v.Y(),v.Z()),volumeMm3=p.Mass())
    for i,name in enumerate(names,1):
        parts=[meta for meta,item in zip(gx["parts"],items) if item[0]==i]
        vol=sum(q["volumeMm3"] for q in parts)
        center={k:sum(q["centroidMm"][k]*q["volumeMm3"] for q in parts)/vol for k in "xyz"}
        # 按几何的体积惯量同比缩放到教学质量。
        props=GProp_GProps()
        for owner,_,shape,_ in items:
            if owner!=i:continue
            sub=GProp_GProps();BRepGProp.VolumeProperties_s(shape,sub);props.Add(sub)
        mat=props.MatrixOfInertia()
        inertia=[mat.Value(r,c)*masses[i-1]/vol for r,c in ((1,1),(2,2),(3,3),(1,2),(1,3),(2,3))]
        bodies.append(dict(id=i,name=name,isFixed=i==1,isCustomMassProps=True,
                      mass=masses[i-1],centerOfMass=center,initialVelocity=xyz(),inertia=inertia,inertiaConvention="tensor",
                      geoEntityIds=[p["partId"] for p in parts],geoEntityNames=[p["name"] for p in parts]))
    scene=dict(id=1,name="起落架初始装配",analysisType="Dynamic",endTime=.4,stepSize=.0005,
               gravity=xyz(),usePreset=True,presetMode="CONTACT")
    doc=dict(formatVersion=1,geometryExchange=gx,motionData=dict(bodies=bodies,joints=joints,scenarios=[scene]))
    (out/gx['stepFile']).write_bytes(raw)
    (out/(title+".motion.json")).write_text(json.dumps(doc,ensure_ascii=False,indent=2,allow_nan=False)+"\n",encoding="utf8")
    print("built",len(bodies),"bodies",len(items),"solids",len(joints),"joints",len(raw),"STEP bytes")


if __name__=="__main__":
    build(Path(sys.argv[1]))
