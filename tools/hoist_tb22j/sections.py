from inspect_step import *
from OCP.BRepAlgoAPI import BRepAlgoAPI_Section
from OCP.gp import gp_Pnt,gp_Dir,gp_Pln
from OCP.TopAbs import TopAbs_EDGE
from OCP.TopoDS import TopoDS_Iterator
def children(s):
    it=TopoDS_Iterator(s)
    while it.More():
        yield it.Value()
        it.Next()
def data(s):
    vs=corners(s)
    return [vs.min(0).tolist(),vs.max(0).tolist()]if len(vs)else[]
if __name__=='__main__':
    root=shape(next(REF.glob('*.stp')))
    top=list(children(root))
    print('top',len(top))
    write(WORK/'top.json',[dict(i=i,solid=len(list(each(t,TopAbs_SOLID))),type=str(t.ShapeType()),bounds=data(t))for i,t in enumerate(top,1)])
    parts=list(each(root,TopAbs_SOLID))
    out={}
    for k in [56,18,9]:
        for x in [-3580,-3230,-2900,0,2200,3100,3370,3500]:
            pl=gp_Pln(gp_Pnt(*station(x,0,0)),gp_Dir(*U))
            shape2=BRepAlgoAPI_Section(parts[k-1],pl).Shape()
            lines=[np.round(((corners(e)-O)@B.T)[:,1:],2).tolist()for e in each(shape2,TopAbs_EDGE)]
            out[str((k,x))]=lines
            if x==0:print(k,len(lines),lines[:6])
    write(WORK/'sections.json',out)