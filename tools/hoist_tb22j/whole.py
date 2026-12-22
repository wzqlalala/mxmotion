"""越坎、爬坡、制动、调姿、臂架伸出，使用实际平台及飞臂关节链。"""
from extender import *
def full(h=.01,rig=False,end=25.5,proj=True,itime=16.,dur=8.,it=32,tol=1e-4,stroke=3500.,**kwargs):
    d=trip(rig=rig,h=h,end=end,**kwargs)
    m=d['motionData'];s=m['scenarios'][0]
    s.update(integratorType='EULER_IMPLICIT',integratorTol=tol,
        integratorMaxIters=it,positionAssemblyPerStep=proj)
    s.pop('linearizedSubsteps',None)
    s.pop('mnfIntegratorType',None)
    extend(m,begin=itime,duration=dur,extent=stroke)
    assert not m['couplings'] and len(m['drives'])==6
    return d
