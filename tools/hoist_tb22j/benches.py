"""重建并校验可在两个产品中直接导入的吊挂与传动台架。"""
from extender import *
def make(y,refine=1,folder=None):
    k=['伸缩缸等效重力加载','三节臂双向钢丝绳传动','三节臂无摩擦对照','三节臂低预紧对照'][y-1]
    d=bench(y==1,t=20.,back=10.5,h=.005/refine,mu=0. if y==3 else .003,tension=610. if y==4 else 5500.)
    m=d['motionData']
    s=m['scenarios'][0]
    s['name']=k
    d['description']=k
    p=(folder or YOKE)/f'T{y:02d}_{k}.motion.json'
    write(p,d)
    st=d['geometryExchange']['stepFile']
    if p.parent!=YOKE:shutil.copy2(YOKE/st,p.parent/st)
    return p
if __name__=='__main__':
    for i in range(1,5):
        make(i)
        make(i,2,WORK/'probes')
