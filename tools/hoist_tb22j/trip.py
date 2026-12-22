"""整车作业顺序的独立工程设定。工作篮始终通过飞臂连接，不执行外吊。"""
from vehicle import *
def ease(t,d):
    return f'(0.5-0.5*cos(3.14159265358979*max(0.0,min(1.0,(t-{t})/{d}))))'
def shift(v,a,b):
    v['commandTableX']=[x if x<6. else round(a+(x-6.25)*b,6)for x in v['commandTableX']]
    v['commandTableY']=[q if x<a else round(q/b,8) for x,q in zip(v['commandTableX'],v['commandTableY'])]
def trip(rig=False,h=.01,n=10,end=20.,low=135.,fast=315.,rise=12.,prop=1.,boost=6.,lvl=True,rot=50.,az=3.4):
    d=start(t=end,h=h,n=n,rig=rig)
    m=d['motionData'];s=m['scenarios'][0]
    s['name']='越坎爬坡、停车与工作平台展开'
    # 低速通过两条轮迹上错位的 90 mm 坎，后轮离坎后加速，进入平台段再制动。
    speed=f"(-{low}*{ease(.3,1.3)}-{fast-low}*{ease(6.1,1.45)})*(1-{ease(9.55,1.9)})"
    for drv in m['drives'][:4]:drv['expression']=speed
    m['drives'][4]['expression']=str(rot)+'*'+ease(rise+.05,az)
    m['drives'][5]['expression']='3500*'+ease(rise+.2,6.8)
    m['drives'][6]['expression']='-40*'+ease(rise+.45,3.1)
    for w in m['hydraulicComponents'][5:7]:shift(w,rise,prop)
    # 同一调平双缸两腔增加背压，按面积比保持启动力不变。
    for w in m['hydraulicCylinders'][3:5]:
        w.update(initialPressureA=3.5+.75*boost,initialPressureB=6.5+boost)
    for node in m['hydraulicNodes'][9:13]:node['initialPressureMPa']+=boost*(.75 if node['id']%2==0 else 1.)
    if lvl:
        for k in [11,12,13]:
            ch=deepcopy(m['hydraulicComponents'][9])
            ch.update(id=k,name=f'调平第{k}腔补油单向阀',outletNodeId=k,schemX=-220+(k-10)*180,schemY=510)
            m['hydraulicComponents'].append(ch)
    return d
