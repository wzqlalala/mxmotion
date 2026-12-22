"""吊挂按现场常见定滑轮和二股承载布置，卷扬输入为绳端相对初始自由长的增量。"""
from run_cases import *
from copy import deepcopy
import math
def v(x=0.,y=0.,z=0.):return dict(x=float(x),y=float(y),z=float(z))
def body(idx,label,m,c,I,fixed=False,v0=None):
    q=dict(id=idx,name=label,enabled=True,isFixed=fixed,isCustomMassProps=True,mass=m,centerOfMass=c,
           inertiaConvention='tensor',inertia=list(I)+[0.,0.,0.],initialVelocity=v0 or v(),initialAngularVelocity=v())
    return q
def link(i,tag,action,base,origin,axis,typ="Translational"):
    return dict(id=i,name=tag,enabled=True,jointType=typ,actionBodyId=action,baseBodyId=base,origin=origin,axis=axis)
def wheel(b,p,axis,r=110.,mu=0.):
    return dict(bodyId=b,center=p,axis=axis,radius=r,wrapSide=1,keepWrap=True,frictionCoeff=mu)
def cable(idx,name,b1,b2,i,j,wheels,k,c,p,slack=0.,width=.1,d=8,area=24):
    return dict(id=idx,name=name,enabled=True,bodyIId=b1,bodyJId=b2,localI=i,localJ=j,pulleys=wheels,
                tensionMode='CapstanFriction' if any(w['frictionCoeff'] for w in wheels) else 'EqualTension',
                preloadMode='PreloadForce',preloadForce=p,initialSlack=slack,stiffness=k,damping=c,engagementWidth=width,
                visualDiameter=d,stressArea=area)
def scenario(name,t,h,n):
    return dict(id=1,name=name,analysisType='Dynamic',enabled=True,gravity=v(z=-9806.65),endTime=t,stepSize=h,
                integratorMaxIters=30,linearizedSubsteps=n,integratorTol=1e-7,integratorType='EULER_IMPLICIT_LINEARIZED',
                solverType='SPARSE_QR',usePreset=False,positionAssemblyPerStep=False,curveRequests=[])
def curve(s,label,cat,b,key,idx=0):
    a=s.setdefault('curveRequests',[])
    colors=['#006AA8','#DC6C18','#188469','#BD364B','#724BA8','#027E96','#8F5932','#657584']
    a.append(dict(requestId=len(a)+1,name=label,sourceType=cat,sourceId=b,variable=key,component=idx,visible=True,color=colors[len(a)%len(colors)]))
def bind(geo,bodies):
    for x in bodies:
        ids=next(a['partIds'] for a in geo['bindings'] if a['bodyId']==x['id'])
        x['geoEntityIds']=ids
        x['geoEntityNames']=[geo['parts'][i-1]['name'] for i in ids]
TITLES=['卷扬起升与制动','悬吊载荷自由摆动','松绳再张紧','二倍率起升','轮槽滑动摩擦对照','双轮转动与轴载']
def build(i,refine=1):
    title=TITLES[i-1]
    double=i>=4
    roll=i==6
    root=CASE/('02_二倍率滑轮组' if double else '01_单滑轮吊挂')
    geo=read(WORK/('双轮导向台架.json'if double else '单轮吊挂台架.json'))
    # 单轮吊重包含绳套与配重。双轮总运动质量同为 200 kg，转动对照将动轮质量拆至独立转子。
    mx=200.
    r=110.
    feed=-1360.
    z=2880.
    hook=1220.
    drum=v(feed,0,z+r)
    top=v(-r*(1+double),0,z)
    eye=v(0,0,hook)
    b=[body(0,'门架与卷扬座',820.,v(-280,110,1840),[9e8,15e8,11e8],True),
       body(1,'配重与动轮架' if double else '吊具与配重',mx-(8 if roll else 0),v(0,0,860),[7.4e6,11.2e6,10.1e6],v0=v(560 if i==2 else 0))]
    joints=[link(1,'导向架升降',1,0,eye,v(z=1))] if double else []
    if roll:
        # 将轮芯、两侧挡边、轴套和衬套从支架重新分配到各自转动体，轴销保持在支座上。
        for bid,tag,center,mount in [(2,'定滑轮',top,0),(3,'动滑轮',eye,1)]:
            ids=[q['partId'] for q in geo['parts'] if q['name'].startswith(tag)]
            assert len(ids)==6
            link0=next(a for a in geo['bindings'] if a['bodyId']==mount)
            link0['partIds']=[k for k in link0['partIds'] if k not in ids]
            geo['bindings'].append(dict(bodyId=bid,partIds=ids))
            b.append(body(bid,tag,8.,center,[29000.,55000.,29000.]))
            joints.append(link(bid,tag+'轴',bid,mount,center,v(y=1),'Revolute'))
    bind(geo,b)
    mu={5:.012,6:.08}.get(i,0.)
    pulleys=[wheel(2 if roll else 0,top,v(y=1),mu=mu)]
    if double:pulleys.append(wheel(3 if roll else 1,eye,v(y=-1),mu=mu))
    tail=v(r,0,z) if double else eye
    # 同一绳的轴向刚度 EA=2.16 MN，按初始受力中心线折算单一等效线性刚度。
    length=top['x']-feed+r*math.pi/2+(z-hook)+(r*math.pi+z-hook if double else 0.)
    k=2160000./length
    c=.55
    load=mx*9.80665/(2 if double else 1)
    pc=cable(1,'主起升钢丝绳',0,0 if double else 1,drum,tail,pulleys,k,c,0 if i==3 else load,12. if i==3 else 0.)
    if i not in [2,3]:
        a=-600.*(2 if double else 1)
        pc.update(winchPayoutEnabled=True,winchInterpolation='ShapePreserving',
                  winchPayout=[[0.,0.],[.2,0.],[1.4,a],[1.9,a],[2.9,a/2],[3.3,a/2]])
    t,h={2:(6.,.002),3:(.36,.0001),6:(3.3,.0005)}.get(i,(3.3,.001))
    s=scenario(title,t,h/refine,1)
    # 有转动惯量时，滑差在换向处的变化很快。按实际 HHT 输出间隔复核，不依赖线性欧拉细分字段。
    s.pop('linearizedSubsteps')
    s.update(integratorType='HHT',integratorAlpha=-.05,integratorMaxIters=40,integratorTol=1e-6)
    for k in range(len(pulleys)+1):curve(s,['卷筒侧张力','承载跨张力' if double else '吊耳侧张力','固定端张力'][k]+' (N)','pulleyCables',1,'SpanTension_'+str(k+1))
    curve(s,'配重上移量 (mm)','bodies',1,'Displacement',2)
    curve(s,'配重升降速度 (mm/s)','bodies',1,'Velocity',2)
    if i==2:curve(s,'横向摆幅 (mm)','bodies',1,'Displacement',0)
    curve(s,'钢丝绳伸长量 (mm)','pulleyCables',1,'Extension')
    curve(s,'定滑轮垂向受力 (N)','pulleyCables',1,'PulleyReaction_1',2)
    if double:curve(s,'动滑轮垂向受力 (N)','pulleyCables',1,'PulleyReaction_2',2)
    if i not in [2,3]:
        curve(s,'放绳量 (mm)','pulleyCables',1,'CablePayout')
        curve(s,'卷扬绳端功率 (W)','pulleyCables',1,'WinchPower')
    if mu:
        for k in range(2):
            curve(s,['定轮','动轮'][k]+'轮槽摩擦功率 (W)','pulleyCables',1,'PulleyLoss_'+str(k+1))
            if roll:curve(s,['定轮','动轮'][k]+'转速 (°/s)','bodies',k+2,'AngularVelocity',1)
    data=dict(bodies=b,joints=joints,pulleyCables=[pc],scenarios=[s])
    geo['upAxis']='Z'
    doc=dict(formatVersion=1,description=title,geometryExchange=geo,motionData=data)
    return root/f'H{i:02d}_{title}.motion.json',doc
if __name__=='__main__':
    for i in range(1,7):
        p,d=build(i)
        write(p,d)
        print(p.name)
