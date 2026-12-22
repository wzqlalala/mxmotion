"""从独立航空模块的参数表和既有教学台架生成主版航空案例。
在主版根目录以 Python 3.12、cadquery-ocp 和 numpy 运行，唯一参数为独立引擎根目录。
"""
import sys,json,zipfile,hashlib,re
from pathlib import Path

INSTRUCTIONS="""MxSim.Motion 航空算例

一、先做一次落震，再改参数复算

新建多体动力学工程，打开“航空 → 落震 → 载入方案”，选“03 主支柱落震.aircraft.json”。
点“计算”。峰值轮载应约为 104.902 kN，最大压缩行程约为 283.564 mm。
点“示功图”查看压缩和回弹。关闭结果窗，在“接地条件”中将下沉速度从 2 m/s 改为 2.25 m/s，再计算一次。
勾选“对比上次”，此时峰值轮载应约为 115.731 kN，最大压缩行程约为 292.351 mm。
可用“导出数据”保存带单位的采样表，用“生成报告”保存曲线、方案参数、指标和事件。

二、换试验时在“载入方案”中打开对应文件

01  核对三处支承载荷之和及支承余度。
02  改变侧偏角，查看纵向和侧向力。
03  比较两种落震速度下的峰值载荷与支柱行程。
04  查看三处接地时刻，反向设置侧倾后再比较。
05  观察越障载荷、转弯轨迹，改变制动力矩比较末速度。
06  调整扭转阻尼，观察摆振增长率随速度的变化。
07  检查收起和上位锁闭合的时间。
08  查看门开至 70° 后开始放下的事件，比较全局时间和本段时间。
09  检查重力应急放下时的动能和锁销余量。
10  切换开关门顺序，检查压差与密封力对铰链力矩的影响。
11  此例特意让门开不到触发角，预计在 2.8 s 超时。检查保留的事件和曲线，再将门开触发角改为 70°、单步超时改为 6 s 后复算。

三、在三维机构里检查支柱

把“12 三维落震与支柱安装.motion.json”和同名 STEP 保存在同一目录。用“主页 → 导入运动数据”打开该 JSON 工程。
在模型树的“力元”下双击“主起落架支柱”，检查两端标记点、全伸长 500 mm 和初充绝压 1.2 MPa。工程已安装支柱，无需再加一根。
从“求解”页运行机构。对比轮地法向力与支柱轴力，查看压缩行程。预期首次接地约为 0.011 s、轮地峰值约为 16.858 kN、最大压缩约为 225.924 mm。

03 和 12 的质量、速度、支柱与轮地条件不同，应分别复核。算例用于学习建模和对比参数，实际设计需要实测数据标定。
详细操作见操作手册第 16.7 节，计算假设和适用范围见设计手册第 10.13 节。
"""

def package(dest):
    plans=sorted(dest.glob("*.aircraft.json"))
    assert [p.name[:2] for p in plans]==[f"{i:02d}" for i in range(1,12)]
    project=dest/"12 三维落震与支柱安装.motion.json"
    step=dest/"12 三维落震与支柱安装.step"
    meta=json.loads(project.read_text(encoding="utf-8"))["geometryExchange"]
    assert step.name==meta["stepFile"] and hashlib.sha256(step.read_bytes()).hexdigest()==meta["sha256"].lower()
    instructions=dest/"算例说明.txt"
    instructions.write_text(INSTRUCTIONS,encoding="utf-8-sig",newline="\r\n")
    items=[instructions,*plans,project,step]
    path=dest.with_suffix(".zip")
    with zipfile.ZipFile(path,"w",zipfile.ZIP_DEFLATED) as out:
        for piece in items:
            out.write(piece,"aircraft/"+piece.name)
    with zipfile.ZipFile(path) as packed:
        assert packed.testzip() is None and len(packed.namelist())==len(items)

def generate(engine):
    from aircraft_rig import build_rig
    repo=Path(__file__).resolve().parents[2]
    dest=repo/'docs/examples/aircraft'
    dest.mkdir(exist_ok=True)
    raw=(engine/'src/motion/aircraft/AircraftFields.inc').read_text(encoding='utf8')
    values={k:float(v) for k,v in re.findall(r'^AC_INPUT\((\w+),\s*([^,]+),',raw,re.M)}
    assert len(values)>90
    def plan(study,**config):
        assert not set(config)-values.keys()
        return {'version':1,'study':study,'parameters':{**values,**config}}
    def write(name,obj):
        (dest/name).write_text(json.dumps(obj,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    samples=[
    ('01 三点静载与支承余度',plan('trim')),
    ('02 单轮联合滑移',plan('tire')),
    ('03 主支柱落震',plan('drop')),
    ('04 侧倾着陆',plan('landing',leftDown_rad=.035,noseUp_rad=.03,sink_m_s=1.8)),
    ('05 滑行越障与转弯制动',plan('taxi',steer_rad=.05,brake_Nm=1800,roadType=1,duration_s=3.5)),
    ('06 摆振速度扫描',plan('shimmy',torsionC_Nms_rad=65,scanStep_m_s=.5)),
    ('07 收起并上锁',plan('retract')),
    ('08 正常放下',plan('extend')),
    ('09 应急放下',plan('emergency')),
    ('10 舱门压差与密封',plan('doors')),
    ('11 门未到位故障',plan('extend',trigger_rad=1.55,timeout_s=2.5))]
    for title,p in samples:write(title+'.aircraft.json',p)
    with zipfile.ZipFile(repo/'docs/examples/landing-gear-drop.zip') as src:
        original=json.loads(src.read('landing-gear-oleo-drop.motion.json').decode('utf8'))
        step=src.read('landing-gear-oleo-drop.step')
    assert hashlib.sha256(step).hexdigest()==original['geometryExchange']['sha256'].lower()
    name='12 三维落震与支柱安装'
    original['geometryExchange']['stepFile']=name+'.step'

    d=original['motionData']
    oleo,=d.pop('scalarForces')
    d['markers']=[dict(id=i+1,name=label,enabled=True,bodyId=oleo['body'+key+'Id'],localPosition=oleo['local'+key],
                   localRotation=dict(w=1.,x=0.,y=0.,z=0.),size=12)
                   for i,(label,key) in enumerate([('外筒上耳','I'),('活塞下耳','J')])]
    tuned=plan('drop',dropMass_kg=458,mainCount=1,wheelMass_kg=26,piston_m2=.002,gasVolume_m3=.00068,maxStroke_m=.24,
               sink_m_s=2.8,speed_m_s=0,precharge_Pa=1.2e6,hole0_m2=55e-6,hole25_m2=50e-6,hole50_m2=45e-6,
               hole75_m2=40e-6,hole100_m2=34e-6,stop_N_m=5e6,stop_Ns_m=1.2e4,duration_s=.35)
    original['aircraft']=tuned
    original['aircraftStruts']=[dict(id=1,name='主起落架支柱',top=1,bottom=2,length_mm=500.,side_N=0.,settings=tuned)]
    s=d['scenarios'][0]
    s['name']='起落架落震与轮地接触'
    s['curveRequests']=[req for req in s['curveRequests'] if req['sourceType']!='scalarForces']
    for i,(variable,unit,color) in enumerate([('支柱轴力','N','D62728'),('压缩行程','mm','316A82'),('气室绝压','MPa','8E5322')]):
        s['curveRequests'].append(dict(id=i+5,name='主起落架支柱 '+variable+' ('+unit+')',sourceType='aircraftStruts',
            sourceName='主起落架支柱',sourceId=1,variable=variable,component=0,color='#'+color,visible=True))
    # 初次回放对比接地力和轴力。位移、行程、压力可单独启用。
    for q in s['curveRequests']:
        q['visible']=q['variable'] in ('NormalForce','支柱轴力')
        if q['variable']=='NormalForce':q['name']='轮地法向力 (N)'
        if q['variable']=='支柱轴力':q['name']='支柱轴力 (N)'
    build_rig(original,dest/(name+'.step'))
    write(name+'.motion.json',original)
    package(dest)
    print('Created',len(samples),'benches, one motion project plus STEP. Original force records removed from copy.')

if __name__=="__main__":
    generate(Path(sys.argv[1]).resolve())
