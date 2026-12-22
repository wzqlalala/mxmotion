"""同类摆动桥的作业锁止用有限刚度、有限转矩表示。阀口锁定的参考面为本算例的平台水平位置。"""
from whole import *
def lock(m,time=11.52,transition=.4,bore=60.,lever=360.,capacity=1750.,tau=.012,limit=26.,solo=False):
    a=np.pi*.25*bore**2
    K=2*lever**2*a**2*m['hydraulicFluid']['bulkModulus']/(capacity*1000)*np.pi/180.
    tauMax=2*lever*a*limit
    r='(0.5-0.5*cos(3.14159265358979*min(1,max(0,(t-%.6g)/%.6g))))'%(time,transition)
    col=m['springs']
    col.append(dict(id=2,name='驻车作业摆动桥双缸保压等效力矩',enabled=True,springType='Torsional',jointId=1,
        freeValue=0.,installValue=0.,preload=0.,stiffness=0.,dampingEnabled=False,damping=0.,springDirectionMode='Bidirectional',
        dampingDirectionMode='Bidirectional',forceFunction=f'-{r}*min({tauMax:.8f},max(-{tauMax:.8f},{K:.8f}*(x+{tau:g}*v)))'))
    curve(m['scenarios'][0],'前桥摆角 (°)','joints',1,'Coordinate')
    curve(m['scenarios'][0],'桥锁反力矩 (N·mm)','springs',2,'SignedForce')
    return K,tauMax
def van(yaw=50.,az=5.4,itime=18.,end=27.5,lockup=True,**kw):
    d=full(rot=yaw,az=az,itime=itime,end=end,**kw)
    m=d['motionData']
    if lockup:lock(m)
    m['drives'][4]['name']=f'转台回转角驱动 {yaw:g}°'
    return d
