"""部件在伸缩节局部坐标系的包络检查。对各轴向滑移区间的外包棱柱和圆柱做保守验证。"""
from stand import *
from OCP.BRepAlgoAPI import BRepAlgoAPI_Common
def bounds(s):
    bn=Bnd_Box()
    BRepBndLib.AddOptimal_s(s,bn,False,False)
    return np.array([bn.CornerMin().Coord(),bn.CornerMax().Coord()])
def span(a,b):
    return np.linalg.norm(np.maximum(np.maximum(a[0]-b[1],b[0]-a[1]),0))
def addtest(extra=True):
    d=read(next(REF.glob('*.motion.json')))
    shapes=list(children(shape(next(REF.glob('*.stp')))))
    assert len(shapes)==106
    other=[]
    for b in d['motionData']['bodies']:
        owner=b['id']
        if owner in (25,26,27) or extra:
            for i in b['geoEntityIds']:
                p=local_solid(shapes[i-1]);bb=bounds(p)
                if owner in (25,26,27) or span(bb,np.array([[-3950,-155,-205],[3900,155,218]]))<80:
                    other.append((owner,str(i),p,bb))
    return other
def localgear():
    asm=Assembly();add_gear(asm)
    return [(b,n,s,bounds(s))for b,n,s,c in asm.parts]
def overlaps(p,q):
    if sep(p,q)>.0001:return False
    common=boolean(BRepAlgoAPI_Common,p,q)
    return mass(common).Mass()>.001
def conservative(bb,rel,lo=-12.,hi=3520.):
    bb=bb.copy()
    bb[0,0]+=min(rel*lo,rel*hi)
    bb[1,0]+=max(rel*lo,rel*hi)
    return bb
def check(add,other,low=-12.,high=3520.,brief=True):
    results=[]
    for i,(b,n,s,bb) in enumerate(add):
        for c,k,q,cc in add[:i]+other:
            rel=(b-c) if c in (25,26,27) else 0
            a=conservative(bb,rel,low,high)
            dm=span(a,cc)
            if dm>5.:continue
            if rel:
                # 轮组实际扫掠小于该外包长方体。两缸同轴配合另按直径和有效搭接校核。
                if n.startswith(('随动缸筒','导向套','缸筒尾轴套')) and k in ('镀铬活塞杆','活塞'):continue
                swept=box(a[0],a[1]-a[0])
                clear=sep(swept,q)
                status='检查'if clear<.0001 else '近'
            else:
                clear=sep(s,q)
                status='重叠'if clear<.0001 and overlaps(s,q) else ('贴合' if clear<.0001 else '近')
            if clear>5.:continue
            results.append([b,n,c,k,status,round(clear,3)])
            if not brief or status in ['检查','重叠']:print(*results[-1])
    return results
if __name__=='__main__':
    parts=addtest();add=localgear()
    write(WORK/'coord.json',[[b,n,np.round(bb,2).tolist()] for b,n,s,bb in parts+add])
    write(WORK/'fit.json',check(add,parts))
