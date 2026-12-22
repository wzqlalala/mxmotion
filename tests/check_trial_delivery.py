"""检查交付文件、目录、模板及试用功能的错误输入。使用 --schema 启用 Draft 7 复核。"""
import importlib.util
import json
import math
import sys
import tempfile
import zipfile
from pathlib import Path


base=Path(next((a for a in sys.argv[1:] if not a.startswith("--")),"docs/examples")).resolve()
ex=base/"measurement"
def unique(pairs):
    out={}
    for k,v in pairs:
        if k in out:
            raise AssertionError(f"同一对象存在重复字段 {k}")
        out[k]=v
    return out


def parse(p):
    return json.loads(p.read_text(encoding="utf-8-sig"),object_pairs_hook=unique)


entries = parse(ex/"练习目录.json")
names=[row["model"] for row in entries]
# 旧练习按原顺序保留，后续追加的每一项同样核对目录、文件与工程。
baseline = [
    "measurement-load", "sequence", "timeout", "pid-measurement", "actuator-feedback",
    "support-moment", "joint-friction", "装配 轴端间隙", "spatial-rod", "beam-0", "beam-1",
    "beam-2", "beam-3", "wheel-100", "wheel-200", "平面压力", "interlock", "sleeves",
    "landing-gear", "aero-panel", "cylinder-direction", "spatial-fourbar", "rolling-road",
    "ribbon-slide", "cable-press", "cable-capstan", "twin-slide-a", "twin-slide-b",
    "station-slide", "route-tray", "engine-harness", "free-lead",
    "engine-branches", "cross-slide", "car-vibration", "satellite-fold", "satellite-fold-clear",
    "satellite-fold-distributed",
]
assert len(entries)==len(set(names))
assert [n.removesuffix(".motion.json").removesuffix(".zip") for n in names[:len(baseline)]]==baseline
assert names[31]=="free-lead.motion.json" and entries[31]["files"]==["route-tray.step"]
lead=parse(ex/names[31])
assert lead["geometryExchange"]["stepFile"]=="route-tray.step"
assert entries[31]["viewDirection"]==lead["geometryExchange"]["initialViewDirection"]
free=lead["motionData"]["flexibleCables"][0]
assert free["endConditionI"]=="Clamped" and free["endConditionJ"]=="Free" and free["bodyJId"]==-1
assert free["elementCount"]==32 and len(free["waypoints"])==4 and not free["contactEnabled"]
release=lead["motionData"]["scenarios"][0]
assert release["gravity"]=={"x":0,"y":0,"z":-9806.65} and release["endTime"]==.4 and release["stepSize"]==.0005
assert sorted(names)==sorted(x.name for x in ex.iterdir() if x.name.endswith((".motion.json",".zip")))
assert all(row.get("page") and row["manual"] and row["steps"] and row["expected"] for row in entries)
for row in entries:
    for x in row["files"]+[row["model"]]:
        assert Path(x).name==x and (ex/x).stat().st_size>0
assert names[28]=="station-slide.motion.json"
# 装车与卫星试验必须用分件装配、绑定及真实线缆，核对每个实例唯一归属。
for index,size,owner_count in ((34,320,2),(35,322,2),(36,322,2),(37,322,3)):
    case=parse(ex/names[index]); geom=case["geometryExchange"]; md=case["motionData"]
    assert len(geom["parts"])==size and len(geom["bindings"])==len(md["bodies"])==owner_count
    assert geom["initialViewDirection"]==entries[index]["viewDirection"]
    assert geom["stepFile"] in entries[index]["files"] and (ex/geom["stepFile"]).stat().st_size>1000000
    ids=sorted(i for group in geom["bindings"] for i in group["partIds"])
    assert ids==list(range(1,size+1))
    for group in geom["bindings"]:
        owner=next(b for b in md["bodies"] if b["id"]==group["bodyId"])
        assert sorted(owner["geoEntityIds"])==sorted(group["partIds"])
    lines=md["flexibleCables"]
    assert md["scenarios"][0]["analysisType"]=="Dynamic"
    if index==34:
        assert len(lines)==4 and sum("harnessBranch" in x for x in lines)==2
        assert sum(len(x.get("harnessGuides",[])) for x in lines)==4
        assert "20[Hz]" in md["drives"][0]["expression"]
    else:
        assert len(lines)==1 and lines[0]["archHeight"]==(36 if index==36 else 12)
        assert lines[0]["elementCount"]==(48 if index==37 else 24)
        assert lines[0].get("contactEnabled",False)==(index==37)
        if index==37:
            assert lines[0]["contactMethod"]=="Distributed" and lines[0]["contactBodyIds"]==[2]
            assert lines[0]["contactMaxSpacing"]==.025 and lines[0]["contactLineStiffness"]==2.
            assert next(b for b in md["bodies"] if b["id"]==2)["geoEntityIds"]==[33]
assert names[30]=="engine-harness.motion.json" and entries[30]["files"]==["engine-harness.step","engine-harness-source.txt"]
harness=parse(ex/names[30])
assert "MIT License" in (ex/"engine-harness-source.txt").read_text(encoding="utf-8-sig")
assert len(harness["geometryExchange"]["parts"])==334 and entries[30]["viewDirection"]==harness["geometryExchange"]["initialViewDirection"]
assert len(harness["motionData"]["flexibleCables"])==2
assert [v["minimumBendRadius"] for v in harness["motionData"]["flexibleCables"]]==[84,66]
assert harness["motionData"]["scenarios"][0]["analysisType"]=="Dynamic"
assert names[29]=="route-tray.motion.json" and entries[29]["page"]=="线缆"
tray=parse(ex/names[29])
assert len(tray["geometryExchange"]["parts"])==20 and entries[29]["files"]==["route-tray.step"]
cable=tray["motionData"]["flexibleCables"][0]
assert len(cable["waypoints"])==4 and cable["outerDiameter"]==4
assert cable["routingClearance"]==2 and cable["minimumBendRadius"]==15
rig=parse(ex/names[28])
binding=rig["geometryExchange"]
assert binding["stepFile"] in entries[28]["files"]
assert binding["instanceOrder"]=="step" and len(binding["parts"])==28
assert [part["partId"] for part in binding["parts"]]==list(range(1,29))
assert binding["bindings"]==[dict(bodyId=0,partIds=list(range(1,22))),dict(bodyId=1,partIds=list(range(22,29)))]
for body,ids in zip(rig["motionData"]["bodies"],binding["bindings"]):
    assert ids==dict(bodyId=body["id"],partIds=body["geoEntityIds"])
clip=rig["motionData"]["flexibleCables"][0]
assert clip["referenceLength"]==158. and clip["waypoints"][0]["materialStation"]==39.25
for row in entries[23:]:
    x,y,z=row["viewDirection"]
    assert all(math.isfinite(a) for a in (x,y,z)) and x*x+y*y>1e-6
# 用随附的圆缆练习独立核对两件成品截面文件。只调整检查外径。
for code,d in ((25,4.6),(27,7.),(28,7.)):
    entry=entries[code-1]
    profiles=[ex/name for name in entry["files"] if name.endswith(".mxsection.json")]
    assert len(profiles)==1 and profiles[0].stat().st_size<=16384
    obj=parse(profiles[0])
    assert set(obj)=={"schemaVersion","format","section","units"} and obj["schemaVersion"]==1
    assert obj["format"]=="MxMotion.CableSection" and obj["section"]["sectionMode"]=="DirectRigidity"
    cable=parse(ex/entry["model"])["motionData"]["flexibleCables"][0]
    E=cable["youngModulus"]
    od=cable["outerDiameter"]
    inside=cable["innerDiameter"]
    area=math.pi*(od**2-inside**2)/4.
    inertia=math.pi*(od**4-inside**4)/64.
    expected={"axialRigidityEA":(E*area,"N"),"bendingRigidityEIy":(E*inertia,"N·mm²"),
              "bendingRigidityEIz":(E*inertia,"N·mm²"),"torsionRigidityGJ":(E*inertia/(1.+cable["poissonRatio"]),"N·mm²"),
              "massPerLength":(area*cable["density"]*1e-6,"kg/m"),"visualDiameter":(od,"mm"),"inspectionDiameter":(d,"mm")}
    assert set(obj["section"])==set(expected)|{"sectionMode"} and set(obj["units"])==set(expected)
    for field,(value,unit) in expected.items():
        assert math.isclose(obj["section"][field],value,rel_tol=1e-13) and obj["units"][field]==unit
with tempfile.TemporaryDirectory() as stage:
    target=Path(stage)
    with zipfile.ZipFile(base/"json-templates.zip") as bundle:
        assert not bundle.testzip()
        # 外发目录仅保留两本手册 PDF 和可用的示例文件，说明随模板压缩包提供。
        # 两版保留本版本的线缆字段与校验规则，发布时与对应源码中的模板逐字节比对。
        alternate=next((a.split("=",1)[1] for a in sys.argv if a.startswith("--sources=")),None)
        source=Path(alternate).resolve() if alternate else Path(__file__).resolve().parents[1]/"docs"/"examples"/"json_templates"
        assert source.is_dir()
        expected={p.name for p in source.iterdir() if p.is_file() and p.suffix in {".md",".py",".json",".step"}}
        assert len(expected)==9 and {"README.md","fourbar-flex.step"}<=expected
        assert len(bundle.namelist())==9 and set(bundle.namelist())==expected
        for name in bundle.namelist():
            assert name==Path(name).name
            content=bundle.read(name)
            assert content==(source/name).read_bytes(),name
            local=base/"json_templates"/name
            if name!="README.md" or local.exists():
                assert local.is_file() and content==local.read_bytes(),name
            (target/name).write_bytes(content)
    rig=parse(target/"03_rigid_flex_autoflex_mnf.motion.json")
    assert rig["geometryExchange"]["stepFile"]=="fourbar-flex.step"
    assert len(rig["geometryExchange"]["parts"])==4
    assert (target/"fourbar-flex.step").read_bytes().startswith(b"ISO-10303-21;")
    spec=importlib.util.spec_from_file_location("validation",target/"validate_motion_json.py")
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    validator=None
    if "--schema" in sys.argv:
        import jsonschema
        validator=parse(target/"motion-model.schema.json")
        jsonschema.Draft7Validator.check_schema(validator)
    checks=list(ex.glob("*.motion.json"))+list(target.glob("*.motion.json"))
    for z in ex.glob("*.zip"):
        with zipfile.ZipFile(z) as bundle:
            objects=[p for p in bundle.namelist() if p.endswith(".motion.json")]
            assert len(objects)==1
            child=target/(z.stem+".motion.json")
            child.write_bytes(bundle.read(objects[0]))
            checks.append(child)
    assert len(checks)==len(entries)+5
    for file in checks:
        data=parse(file)
        err,warn=module.validate_file(file,validator)
        assert not err and not warn,(file.name,err[:3],warn[:2])

    counts={True:0,False:0}
    def trial(name,fn,must_pass=False):
        data=parse(ex/(name+".motion.json"))
        fn(data["motionData"])
        f=target/"边界输入.motion.json"
        f.write_text(json.dumps(data,ensure_ascii=False),encoding="utf-8-sig")
        errors,_=module.validate_file(f,validator)
        assert bool(errors)!=must_pass,(name,errors[:3])
        counts[must_pass]+=1
    trial("support-moment",lambda d:d["vectorForces"][0].update(actionPointMode="BodyFixed"),True)
    trial("support-moment",lambda d:d["vectorForces"][0].update(actionPointMode="GlobalFixed"),True)
    trial("support-moment",lambda d:d["vectorForces"][0].update(actionPointMode="Other"))
    trial("support-moment",lambda d:d["vectorForces"][0].update(actionPointMode="BodyFixed",loadType="Torque"))
    trial("support-moment",lambda d:d["vectorForces"][0].update(actionPointMode="BodyFixed",actionPoint={"x":1}))
    trial("aero-panel",lambda d:d["vectorForces"][0].update(actionPointMode="BodyFixed"))
    def distribution(valid=False,**changes):
        trial("satellite-fold-distributed",lambda d:d["flexibleCables"][0].update(changes),valid)
    distribution(contactMethod="unrecognized")
    distribution(contactMaxSpacing=0)
    distribution(contactMaxSpacing=False)
    distribution(contactLineStiffness=-1)
    distribution(contactLineDamping=-1)
    distribution(contactLineDamping="0")
    distribution(True,contactMethod="Node")
    distribution(True,contactMaxSpacing=.2,contactLineDamping=0.)
    for key in ("contactMaxSpacing","contactLineStiffness","contactLineDamping"):
        trial("satellite-fold-distributed",lambda d:d["flexibleCables"][0].pop(key))
    def aero(**settings):
        trial("aero-panel",lambda d:d["vectorForces"][0]["aerodynamics"].update(**settings))
    aero(referenceAreaM2=0)
    aero(densityKgM3=-1)
    aero(polar=[[0,.5,.2],[0,.7,.2]])
    aero(polar=[[0,.5,.2],[1,.7,-.2]])
    aero(polar=[])
    trial("aero-panel",lambda d:d["vectorForces"][0].pop("direction"))
    trial("aero-panel",lambda d:d["vectorForces"][0]["aerodynamics"].update(polar=[],cl=.5,cd=.04),True)
    trial("cylinder-direction",lambda d:d["electroImports"][0].pop("modelKind"))
    trial("cylinder-direction",lambda d:d["hydraulicCylinders"][0].update(extensionDirection="None"))
    trial("sleeves",lambda d:d["autoFlexBodies"][0].update(interfaceMergeToleranceMm=-.2))
    trial("rolling-road",lambda d:d["scenarios"][0].update(linearizedSubsteps=1.5))
    trial("ribbon-slide",lambda d:d["flexibleCables"][0].update(stretchMode="Scale",restLengthScale=.98),True)
    trial("ribbon-slide",lambda d:d["flexibleCables"][0].update(stretchMode="Force",preloadForce=10.),True)
    trial("ribbon-slide",lambda d:d["flexibleCables"][0].update(stretchMode="Unknown"))
    trial("ribbon-slide",lambda d:d["flexibleCables"][0].update(preloadForce=-.001))
    trial("ribbon-slide",lambda d:d["flexibleCables"][0].update(restLengthScale=.05))
    trial("ribbon-slide",lambda d:d["flexibleCables"][0].update(preloadForce=.5,restLengthScale=.99))
    for d in (-1, "7", True, None, [], {}):
        trial("twin-slide-a",lambda md:md["flexibleCables"][0].update(inspectionDiameter=d))
        trial("route-tray",lambda md:md["flexibleCables"][0].update(routingClearance=d))
        trial("route-tray",lambda md:md["flexibleCables"][0].update(minimumBendRadius=d))
    for d in (0, 7.0):
        trial("twin-slide-a",lambda md:md["flexibleCables"][0].update(inspectionDiameter=d),True)
        trial("route-tray",lambda md:md["flexibleCables"][0].update(routingClearance=d),True)
        trial("route-tray",lambda md:md["flexibleCables"][0].update(minimumBendRadius=d),True)
    # 单线初态与自然形状、原长定义正交。省略该项沿用安装状态。
    def start(value,ok=False,**settings):
        trial("free-lead",lambda d:d["flexibleCables"][0].update(dynamicStart=value,**settings),ok)
    for value in ("Static","",0,True,None,[],{}):
        start(value)
    start("Installed",True)
    start("Equilibrium",True)
    start("Equilibrium",formulation="ANCFCable")
    start("Equilibrium",contactEnabled=True)
    start("Equilibrium",endConditionI="Pinned")
    start("Equilibrium",contactEnabled="false")
    def middle_clamp(d):
        row=d["flexibleCables"][0]
        row.update(dynamicStart="Equilibrium",endConditionI="Pinned")
        row["waypoints"][0].update(clampMode="Clamped",bodyId=row["bodyIId"])
    trial("free-lead",middle_clamp,True)
    def length(ok=False,**kwargs):
        trial("twin-slide-a",lambda d:d["flexibleCables"][0].update(**kwargs),ok)
    for value in (-2.,0.,1.,None,"120",True,[],{}):
        length(stretchMode="Length",referenceLength=value)
    length(stretchMode="Length")
    length(referenceLength=153.)
    length(stretchMode="Length",referenceLength=153.,preloadForce=2.)
    length(stretchMode="Length",referenceLength=153.,restLengthScale=.99)
    length(stretchMode="xx")
    length(True,stretchMode="Length",referenceLength=153.25)
    length(True,stretchMode="Length",referenceLength=155.)
    def station(ok=False,**settings):
        trial("station-slide",lambda d:d["flexibleCables"][0]["waypoints"][0].update(**settings),ok)
    for value in (-1.,0.,1.,157.,158.,159.,True,"39",None,[],{}):
        station(materialStation=value)
    station(clampMode="Free")
    station(True,clampMode="Pinned")
    station(True,materialStation=39.5)
    def mid(change,ok=False):
        trial("station-slide",lambda d:change(d["flexibleCables"][0]),ok)
    mid(lambda c:c["waypoints"][0].pop("materialStation"),True)
    mid(lambda c:c.update(formulation="ANCFCable"))
    mid(lambda c:c.update(routeMode="Straight"))
    mid(lambda c:c.update(waypoints=[]))
    mid(lambda c:c.update(stretchMode="Force",referenceLength=0))
    for value,ok in ((30.,False),(39.25,False),(39.55,False),(82.,True),(None,True)):
        def add_point(c):
            second=dict(bodyId=1,clampMode="Pinned",point=dict(x=80,y=0,z=0))
            if value is not None: second["materialStation"]=value
            c["waypoints"].append(second)
        mid(add_point,ok)
    # 双线算例只验证离线契约，安装坐标与原生节点的精确重合由求解器复核。
    def relation(change,ok=False):
        def edit(md):
            a,b=md["flexibleCables"]
            change(a,b)
        trial("twin-slide-a",edit,ok)

    def branch(a,b,**options):
        br=dict(mainId=b["id"],mainNode=4,mainElements=b["elementCount"],end="I",mode="Weld")
        br.update(options)
        a.update(harnessBranch=br,endConditionI="Free")

    def guide(a,**options):
        g=dict(node=4,elementCount=a["elementCount"],bodyId=-1,mode="Slide",axis=dict(x=1,y=2,z=3))
        g.update(options)
        a.setdefault("harnessGuides",[]).append(g)

    def contact(a,b,**options):
        c=dict(otherId=b["id"],stiffness=10,damping=0,ramp=.1)
        c.update(options)
        a.setdefault("cableContacts",[]).append(c)

    for key in ("mainId","mainNode","mainElements","end","mode"):
        relation(lambda a,b:(branch(a,b),a["harnessBranch"].pop(key)))
    for key in ("node","elementCount","bodyId","mode"):
        relation(lambda a,b:(guide(a),a["harnessGuides"][0].pop(key)))
    for key in ("otherId","stiffness","damping","ramp"):
        relation(lambda a,b:(contact(a,b),a["cableContacts"][0].pop(key)))
    relation(branch,True)
    relation(lambda a,b:branch(a,b,mode="Pivot"),True)
    relation(lambda a,b:(a.update(endConditionJ="Free"),branch(a,b,end="J")),True)
    for key in ("harnessBranch","harnessGuides","cableContacts"):
        for bad in (None,1,"",{},[None]):
            relation(lambda a,b:a.update({key:bad}))
    for settings in (dict(mainId=999),dict(mainId=True),dict(mainNode=0),dict(mainNode=24),
                     dict(mainElements=23),dict(end="J"),dict(end="K"),dict(mode="Clamp")):
        relation(lambda a,b:branch(a,b,**settings))
    relation(lambda a,b:branch(a,a))
    relation(lambda a,b:(branch(a,b),branch(b,a)))
    relation(lambda a,b:(branch(a,b),guide(b)))
    relation(lambda a,b:(branch(a,b),guide(a,node=0)))
    relation(lambda a,b:(branch(a,b),b.update(enabled=False)))
    relation(lambda a,b:(branch(a,b),b.update(dynamicStart="Equilibrium")))
    relation(lambda a,b:(branch(a,b),a.update(formulation="ANCFCable")))
    relation(lambda a,b:(branch(a,b),b.update(formulation="ANCFCable")))
    relation(lambda a,b:(branch(a,b),contact(b,a)))
    def siblings(md,shared):
        a,b=md["flexibleCables"]
        c=dict(a,id=123)
        md["flexibleCables"].append(c)
        branch(a,b)
        branch(c,b,mainNode=4 if shared else 6)
        contact(a,c)
    trial("twin-slide-a",lambda md:siblings(md,True))
    trial("twin-slide-a",lambda md:siblings(md,False),True)
    relation(lambda a,b:guide(a),True)
    for mode in ("Pivot","Clamp"):
        relation(lambda a,b:(guide(a,mode=mode,bodyId=1),a["harnessGuides"][0].pop("axis")),True)
    for settings in (dict(node=True),dict(node=0),dict(node=25),dict(elementCount=23),
                     dict(mode="Weld"),dict(bodyId=999),dict(bodyId=False),dict(axis=None),
                     dict(axis=dict(x=0,y=0,z=1.e-10)),dict(axis=dict(x=0,y=True,z=1))):
        relation(lambda a,b:guide(a,**settings))
    relation(lambda a,b:(guide(a),a["harnessGuides"][0].pop("axis")))
    relation(lambda a,b:(guide(a),guide(a)))
    relation(lambda a,b:(guide(a),a.update(dynamicStart="Equilibrium")))
    trial("twin-slide-a",lambda md:(md["bodies"][1].update(enabled=False),guide(md["flexibleCables"][0],bodyId=1)))
    relation(contact,True)
    relation(lambda a,b:contact(a,a),True)
    relation(lambda a,b:(contact(a,b),contact(b,a)))
    relation(lambda a,b:(contact(a,a),contact(a,a)))
    relation(lambda a,b:(contact(a,a),a.update(elementCount=2)))
    relation(lambda a,b:(contact(a,b),b.update(enabled=False)))
    relation(lambda a,b:(contact(a,b),b.update(dynamicStart="Equilibrium")))
    relation(lambda a,b:(contact(a,b),b.update(sectionMode="Rectangular")))
    relation(lambda a,b:(contact(a,b),b.update(sectionMode="DirectRigidity",inspectionDiameter=0)))
    relation(lambda a,b:(contact(a,b),b.update(sectionMode="DirectRigidity",inspectionDiameter=7)),True)
    relation(lambda a,b:contact(a,b,friction=.2,transitionSpeed=1),True)
    relation(lambda a,b:(contact(a,b,friction=.2,transitionSpeed=1),b.update(formulation="ANCFCable")))
    relation(lambda a,b:(contact(a,b,friction=0),b.update(formulation="ANCFCable")),True)
    for settings in (dict(otherId=999),dict(otherId=[]),dict(stiffness=0),dict(stiffness=10**350),dict(damping=-1),dict(ramp=0),
                     dict(damping=False),dict(friction=-1),dict(friction=.2),dict(transitionSpeed=0),
                     dict(friction=.2,transitionSpeed="1")):
        relation(lambda a,b:contact(a,b,**settings))
    def seq(i,**settings):
        trial("landing-gear",lambda d:d["scenarios"][0]["actionSequence"][i].update(**settings))
    seq(2,afterIds=[1,12345])
    seq(2,afterIds=[1,4])
    seq(2,settleTime=.2,reachTimeout=.1)
    seq(2,timeBase="Unknown")
    seq(2,join="None")
    trial("landing-gear",lambda d:d["scenarios"][0]["actionSequence"][2].pop("afterId"),True)
    print(f"{len(entries)} 项练习、5 个模板、{counts[False]} 个无效输入和 {counts[True]} 个可选写法通过，Schema={bool(validator)}")
