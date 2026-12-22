"""原车工况分解。将实际 STEP 道面顶部折线读回，导入车辆轮胎模块。"""
from bridge_mesh import apply
from hoist import *
import re
def profile(src):
    text=next(REF.glob('*.stp')).read_text(encoding='latin-1')
    pos=text.index("MANIFOLD_SOLID_BREP('Road_"+src+"'")
    start=text.rfind('MANIFOLD_SOLID_BREP(',0,pos)
    pts={}
    for item in re.findall(r"CARTESIAN_POINT\('',\(([^)]+)\)",text[start:pos]):
        x,y,z=map(float,item.split(','))
        if z>=-1: pts[x]=max(pts.get(x,-10000.),z)
    assert len(pts)==12,(src,pts)
    return [[k,v]for k,v in sorted(pts.items())]
def tires(doc):
    m=doc['motionData']
    r=read(BASE/'docs/examples/measurement/rolling-road.motion.json')['pluginExtensions']['vehicle']
    e=[]
    for no in range(1,5):
        left=bool(no%2);rear=no>2
        side=('左' if left else '右')+('后' if rear else '前')
        name=('LeftLane' if left else 'RightLane')+('Rear' if rear else '')
        b=next(b for b in m['bodies'] if b['id']==no+10)
        samples=profile(name)
        tr=deepcopy(r['entities'][0])
        tr.update(id=no,primaryBodyId=no+10,name=side+'轮胎',hardpointOrigin=b['centerOfMass'])
        tr['params'].update(roadId=no+4,verticalStiffnessNmm=1350.,verticalDampingNsmm=8.,
                            regularizationMmS=300.,unloadedRadiusMm=492.,longitudinalStiffN=148000.,
                            corneringStiffNRad=110000.,camberStiffNRad=6000.,rollingResistance=.015,
                            trailMm=12.,torsionNmmRad=0.,patchRadiusMm=90.)
        e.append(tr)
        e.append(dict(id=no+4,name=side+'轮道面纵剖',enabled=True,kind=2,subType='Profile',
                      axisDir=v(z=1),hardpointOrigin=v(y=b['centerOfMass']['y']),
                      params=dict(frictionMu=.88,samples=samples,longitudinalAxis=[1,0,0])))
    r.update(nextId=9,entities=e)
    doc['pluginExtensions']=dict(vehicle=r)
    m['contacts']=[]
    for req in m['scenarios'][0]['curveRequests']:
        if req['sourceType']=='contacts':
            i=req['sourceId']
            m['sensors'].append(dict(id=20+i,name=req['name'].split(' (')[0],sensorType='Output',enabled=True,sourceType='tires',sourceId=i,variable='Fz'))
            req.update(sourceType='sensors',sourceId=20+i,variable='SensorValue')
def start(t=10.5,h=.01,n=10,rig=False,tyre=True,straight=True):
    path=next(REF.glob('*.motion.json'))
    d=read(path)
    m=d['motionData']
    if rig:m['autoFlexBodies']=[]
    else:apply(d)
    s=m['scenarios'][0]
    s.update(endTime=t,stepSize=h,integratorType='EULER_IMPLICIT_LINEARIZED',mnfIntegratorType='EULER_IMPLICIT_LINEARIZED',
             linearizedSubsteps=n,integratorTol=1e-6,positionAssemblyPerStep=False)
    if tyre:tires(d)
    if straight:
        steer=m['hydraulicComponents'][4]
        steer['commandTableY']=[0.]*len(steer['commandTableX'])
    return d
