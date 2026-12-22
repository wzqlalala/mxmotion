"""把原车实际飞臂剖分固化到副本。校核单元与各销点，保留原材料和边界分组。"""
from results import *
def extract_fly():
    # 已有原始模型短时结果时，可指定文件路径，避免依赖试用目录中的自动编号。
    if len(sys.argv) > 1:
        source = Path(sys.argv[1])
    else:
        meta = read(WORK/'runs/prob01/main/manifest.json')
        source = WORK/'runs/prob01/main'/(next(iter(meta['models']))+'.mxmres')
    rd=dict(chunks(source.read_bytes()))['flex']
    assert rd.get('iii')==(1,1,31)
    nodes=rd.doubles().reshape(-1,3)
    rd.take(rd.num()*4)
    for _ in range(rd.num()):rd.doubles()
    tet=np.frombuffer(rd.take(rd.num()*4),dtype='<i4').reshape(-1,4)
    p=nodes[tet]
    vol=np.linalg.det(p[:,1:]-p[:,:1])/6
    assert min(vol)>0
    joints=read(next(REF.glob('*.motion.json')))['motionData']['joints']
    for j in joints:
        if 31 in (j['actionBodyId'],j['baseBodyId']):
            p=[j['origin'][k] for k in 'xyz']
            n=nodes[np.linalg.norm(nodes-p,axis=1)<30.]
            assert len(n)>=3 and np.linalg.norm(n.mean(axis=0)-p)<1.
    print('节点、单元、质量',len(nodes),len(tet),vol.sum()*7.85e-6)
    write(WORK/'fly-mesh.json',dict(nodes=[dict(zip('xyz',map(float,x)))for x in nodes],tetrahedra=tet.tolist()))
def apply(d):
    f=d['motionData']['autoFlexBodies'][0]
    mesh=read(WORK/'fly-mesh.json')
    # 销轴内圈约束各 6 个节点。明确写出边界，避免两个端的自动扩区策略约束到臂板。
    centres=[np.array([j['origin'][k] for k in 'xyz'])for j in d['motionData']['joints'] if j['id'] in (35,36,41)]
    nodes=np.array([[n[k]for k in 'xyz'] for n in mesh['nodes']])
    locks=[np.flatnonzero(np.linalg.norm(nodes-o,axis=1)<=f['connectionRadius']).tolist()for o in centres]
    assert len(locks)==3 and all(len(g)==6 for g in locks) and len(set(sum(locks,[])))==18
    f.update(mesh=mesh,attachGroups=locks,reductionMethod='InMemory')

if __name__=='__main__':
    extract_fly()
