"""在滑移副基向量中实测原车零件投影范围。"""
from run_cases import *
from OCP.STEPControl import STEPControl_Reader
from OCP.TopExp import TopExp_Explorer
from OCP.TopAbs import TopAbs_SOLID,TopAbs_VERTEX
from OCP.TopoDS import TopoDS
from OCP.BRep import BRep_Tool
from OCP.BRepGProp import BRepGProp
from OCP.GProp import GProp_GProps
from OCP.BRepCheck import BRepCheck_Analyzer
import numpy as np
def each(s,typ):
    e=TopExp_Explorer(s,typ)
    while e.More():
        yield e.Current()
        e.Next()
def shape(path):
    reader=STEPControl_Reader()
    reader.ReadFile(str(path))
    reader.TransferRoots()
    return reader.OneShape()
def corners(s):return np.array([BRep_Tool.Pnt_s(getattr(TopoDS,"Vertex_s",TopoDS.Vertex)(v)).Coord() for v in each(s,TopAbs_VERTEX)])
U=np.array([.9673,0.,-.253635]);U=U/np.linalg.norm(U)
V=np.array([0.,1.,0.])
W=np.cross(U,V)
B=np.array([U,V,W])
O=np.array([1446.,0.,1593.])
def station(x,y,z):return O+np.array([x,y,z])@B
if __name__=='__main__':
    g=read(next(REF.glob('*.motion.json')))['geometryExchange']
    root=shape(next(REF.glob('*.stp')))
    data=[]
    for i,s in enumerate(each(root,TopAbs_SOLID),1):
        q=GProp_GProps()
        BRepGProp.VolumeProperties_s(s,q)
        p=np.array(q.CentreOfMass().Coord())
        xv=corners(s)
        loc=(xv-O)@B.T
        data.append(dict(id=i,orderName=g['parts'][i-1]['name'] if i<=106 else '',center=p.tolist(),volume=q.Mass(),
                         world=[xv.min(0).tolist(),xv.max(0).tolist()],local=[loc.min(0).tolist(),loc.max(0).tolist()]))
    write(WORK/'bounds.json',data)
    for x in data:
        if x['id'] in (9,18,20,28,56,58,97,101,103) or (abs(x['center'][1])<20 and x['local'][1][0]-x['local'][0][0]>2500):
            print(x['id'],x['orderName'],np.round(x['center']),np.round(x['local']).ravel(),round(x['volume']/1e6,1))
    print(len(data))
