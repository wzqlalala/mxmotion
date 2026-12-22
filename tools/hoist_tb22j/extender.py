"""相同伸缩缸和钢丝绳同时用于带载台架和整车。单位为 mm、s、kg、N、MPa、L/min。"""
from stand import *
from trip import trip
from copy import deepcopy
def place(vv):return xyz(station(*vv))
def meas(mid,jid,tag,kind='JointCoordinate'):
    return dict(id=mid,name=tag,enabled=True,sensorType='JointReaction',targetJointId=jid,variable=kind)
def initial(g,idx):
    return next(t for t in g['bodies'] if t['id']==idx)
REFM=read(next(REF.glob('*.motion.json')))['motionData']
M2=initial(REFM,26)['mass']
M3=sum(initial(REFM,i)['mass'] for i in range(27,37))
AXG=-9.80665*U[2]
def ropes(m,tension=5500,mu=.003,bias=True):
    m['couplings']=[row for row in m.get('couplings',[]) if row.get('firstJointId')!=29 and row.get('secondJointId')!=30]
    m['pulleyCables']=[]
    for idx,path in enumerate(ROUTES,1):
        a,b,p,d,r=layout(path)
        # 两条伸出索向前拉末节，两条回缩索向后拉。每侧均分轴向重力，反向时允许单边松弛。
        shift=(1. if idx>=3 else -1.)*M3*AXG/4 if bias else 0.
        L=abs(a[0]-p[0])+abs(b[0]-p[0])+np.pi*r
        line=cable(idx,path[0]+'钢丝绳',25,27,place(a),place(b),[wheel(26,place(p),xyz(d@B),r,mu)],
                   90000.*47./L,1.35,tension+shift,width=.25,d=10.,area=47.)
        m['pulleyCables'].append(line)
def extend(m,begin=1.,duration=8.,back=None,backtime=8.,gain=125.,extent=3500.,mass=None,mu=.003,tension=5500.,speed=.0,feed=0.,a0=5.,visc=12.,single=False):
    if not single:ropes(m,tension,mu)
    m['drives']=[x for x in m.get('drives',[])if x.get('targetJointId') not in [29,30]]
    ss=m.setdefault('sensors',[])
    ss.append(meas(29,29,'二节臂实测行程'))
    ss.append(meas(31,29,'二节臂伸缩速度','JointRate'))
    if not single:ss.append(meas(30,30,'三节臂相对行程'))
    # 阀芯归一化指令。目标只进入阀口反馈，伸缩运动完全由缸力产生。
    y=f'step(t,{begin:g}s,0mm,{begin+duration:g}s,{extent:g}mm)'
    if back is not None:y+=f'-step(t,{back:g}s,0mm,{back+backtime:g}s,{extent:g}mm)'
    signal=f'({y}-prev(S29,0mm))/{gain:g}mm'
    if speed:signal+=f'-prev(S31,0[mm/s])*{speed:g}s/{gain:g}mm'
    if feed:
        for tm,du,di in [(begin,duration,1),(back,backtime,-1)]:
            if tm is not None:
                phase=f'min(1,max(0,(t-{tm:g}s)/{du:g}s))'
                signal+=f'+({di*feed:g})*{phase}*(1-{phase})*4'
    cmd='min(0.98,max(-0.98,'+signal+'))'
    AA=np.pi*80**2/4;AB=np.pi*(80**2-55**2)/4
    pb=float((AA*a0+AXG*((M2+2*M3) if mass is None else mass))/AB)
    m['hydraulicNodes'].extend([dict(id=i,name=label,enabled=True,nodeType='Chamber',initialPressureMPa=pr,
                                     volumeMl=710.,schemX=460,schemY=yy)
                                 for i,label,pr,yy in [(14,'伸缩缸无杆腔',a0,640),(15,'伸缩缸有杆腔',pb,730)]])
    m['hydraulicComponents'].append(dict(id=14,name='主臂伸缩比例换向阀',enabled=True,componentType='ServoValve',
                    centerMode='ClosedCenter',portPNodeId=3,portTNodeId=1,portANodeId=14,portBNodeId=15,
                    ratedFlowLpm=170.,ratedPressureDropMPa=3.5,responseTimeMs=25.,underlap=0.,commandExpression=cmd,
                    schemX=158,schemY=685))
    for k in (14,15):
        m['hydraulicComponents'].append(dict(id=k+1,name='伸缩缸补油单向阀'+(' A' if k==14 else ' B'),enabled=True,
                    componentType='CheckValve',inletNodeId=1,outletNodeId=k,crackingPressureMPa=.05,
                    ratedFlowLpm=90.,ratedPressureDropMPa=.2,schemX=158+(k-14)*220,schemY=895))
    m['hydraulicCylinders'].append(dict(id=6,name='主臂伸缩液压缸',mountMode='Joint',enabled=True,targetJointId=29,
                extensionDirection='AlongAxis',pistonDiameter=80.,rodDiameter=55.,stroke=3650.,initialStroke=75.,
                deadVolumeA=240000.,deadVolumeB=160000.,initialPressureA=a0,initialPressureB=pb,portANodeId=14,portBNodeId=15,
                supplyMode='ExternalCircuit',ratedFlowLpm=170.,viscousFriction=visc,internalLeakage=0.,
                commandExpression='0',schemX=705,schemY=685))
    s=m['scenarios'][0]
    curve(s,'二节臂相对行程 (mm)','joints',29,'Coordinate')
    if not single:curve(s,'三节臂相对行程 (mm)','joints',30,'Coordinate')
    for key,label in [('Force','伸缩缸轴向力 (N)'),('PressureA','伸缩缸无杆腔压力 (MPa)'),('PressureB','伸缩缸有杆腔压力 (MPa)'),('FlowA','伸缩缸无杆腔流量 (L/min)')]:
        curve(s,label,'hydraulicCylinders',6,key)
    curve(s,'伸缩阀指令','hydraulicComponents',14,'ControlSignal')
    if not single:
        for i,p in enumerate(ROUTES,1):
            curve(s,p[0]+'绳末节侧张力 (N)','pulleyCables',i,'SpanTension_2')
            curve(s,p[0]+'轮轴向承载分量 X (N)','pulleyCables',i,'PulleyReaction_1',0)
def bench(single=False,t=20.,h=.005,**params):
    name='伸缩缸带载台架' if single else '三节臂剖视传动台架'
    geo=read(WORK/(name+'.json'))
    m=dict(bodies=[deepcopy(initial(REFM,i)) for i in ([25,26]if single else [25,26,27])],joints=[deepcopy(j)for j in REFM['joints'] if j['id']in ([29] if single else [29,30])],
           scenarios=[scenario(name,t,h,1)],hydraulicFluid=deepcopy(REFM['hydraulicFluid']),hydraulicNodes=deepcopy(REFM['hydraulicNodes'][:3]),
           hydraulicComponents=deepcopy(REFM['hydraulicComponents'][:4]),hydraulicCylinders=[],sensors=[])
    m['scenarios'][0].update(integratorType='EULER_IMPLICIT',integratorTol=1e-4,integratorMaxIters=32)
    m['scenarios'][0].pop('linearizedSubsteps')
    m['bodies'][0].update(isFixed=True,name='固定支架')
    if single:
        m['bodies'][1].update(mass=M2+2*M3,name='二节臂等效加载滑台')
    else:
        m['bodies'][2].update(mass=M3,name='三节臂及臂端等效负载')
    bind(geo,m['bodies'])
    extend(m,single=single,**params)
    return dict(formatVersion=1,geometryExchange=geo,description=name,motionData=m)
