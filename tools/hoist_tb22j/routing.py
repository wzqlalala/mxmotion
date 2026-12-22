"""在原 STEP 的三个伸缩节内检查跨绳中心线和滑轮的相对扫掠空间。"""
from sections import *
from rig_step import *
from OCP.BRepExtrema import BRepExtrema_DistShapeShape
from OCP.BRepBuilderAPI import BRepBuilderAPI_MakeEdge
from OCP.BRepPrimAPI import BRepPrimAPI_MakePrism
ROUTES=[
 ('左伸出',-3660.,-3110.,730.,66.,104.,66.,-76.),
 ('右伸出',-3660.,-3110.,730.,-66.,104.,-66.,-76.),
 ('下回缩',2620.,-3360.,-3770.,138.5,-115.,-114.,-115.),
 ('上回缩',2620.,-3360.,-3770.,-138.5,165.,114.,165.)]
def layout(path):
    name,ax,bx,x,y,z,yy,zz=path
    g=1 if x>ax else -1
    p=np.array([x,(y+yy)/2,(z+zz)/2])
    delta=np.array([0.,y-yy,z-zz])
    r=np.linalg.norm(delta)*.5
    d=np.cross(delta/(2*r),X*g)
    return (np.array([ax,y,z]),np.array([bx,yy,zz]),p,d,r)
def sep(a,b):
    q=BRepExtrema_DistShapeShape(a,b)
    if not q.IsDone():raise ValueError(a)
    return q.Value()
def local_solid(s):return transform(s,B,-B@O)
def candidate_ids(m):
    by={b['id']:b['geoEntityIds'] for b in m['bodies'] if b['id']in (25,26,27)}
    return by
def arm_parts():
    doc=read(next(REF.glob('*.motion.json')))
    parts=list(children(shape(next(REF.glob('*.stp')))))
    assert len(parts)==106
    return {k:{i:local_solid(parts[i-1])for i in ids} for k,ids in candidate_ids(doc['motionData']).items()}
def test(parts,route,stroke=3505.):
    name=route[0];a,b,p,d,r=layout(route)
    checks=[]
    # 对应每个节的参考系，直跨两端在全行程内的极值给出该段扫掠。绳径、轮缘和安装板另算。
    for bid,group in parts.items():
        k=bid-25
        for z,pt,l in [('I',a,0),('J',b,2)]:
            xs=[pt[0],pt[0]+(l-k)*stroke,p[0],p[0]+(1-k)*stroke]
            edge=BRepBuilderAPI_MakeEdge(gp_Pnt(min(xs),*pt[1:]),gp_Pnt(max(xs),*pt[1:])).Edge()
            values={i:sep(edge,s) for i,s in group.items()}
            checks.append([bid,z,sorted(values.items(),key=lambda t:t[1])[:2]])
        start=p+min((1-k)*stroke,0.)*X
        disk=cyl(start-8*d,d,r+6.,16.)
        # 同一姿态下的轮缘和轴向直移路径，实心外接圆盘加中间矩形扫掠段。
        shapes=[disk]
        if k!=1:
            shapes+=[cyl(start+stroke*X-8*d,d,r+6.,16.)]
            tr=np.column_stack((X,np.cross(d,X),d))
            shapes+=[transform(box((0.,-r-6.,-8.),(stroke,2*r+12.,16.)),tr,start)]
        vs={i:min(sep(wheel,s)for wheel in shapes)for i,s in group.items()}
        checks.append([bid,'P',sorted(vs.items(),key=lambda t:t[1])[:2]])
    return checks
if __name__=='__main__':
    parts=arm_parts()
    out={}
    for path in ROUTES:
        a=test(parts,path)
        out[path[0]]=a
        print(path[0], ' '.join(str(b)+k+'='+str(i)+':'+str(round(d,2))for b,k,((i,d),_) in a),flush=True)
    write(WORK/'space.json',out)