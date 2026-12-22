"""抽取三节臂的运动尺寸做剖视台架。每个轮和锚具均按同一套绳路坐标装配。"""
from routing import *
from hoist import *
YOKE=CASE/'03_伸缩传动台架'
def steel(a,owner,b,o,c):
    a.push(owner,b,o,c)
def add_gear(asm,ropes=True):
    q=asm.push
    # 缸杆固定，缸筒随二节臂伸出。杆端、后盖、前导向套及筒头耳板分件。
    def ax(x):return np.array([x,0.,14.])
    q(25,'伸缩缸固定销座',box((-3918,-68,-55),(160,136,112)),DARK)
    q(25,'后座横隔板',box((-3934,-147.5,-156),(16,295,332)),DARK)
    # 后盖内侧 430、活塞工作面 355，初始伸出 75。全伸时活塞距导向套仍有 210。
    q(25,'镀铬活塞杆',cyl(ax(-3758),X,27.5,4068),SILVER)
    q(25,'活塞',cyl(ax(310),X,39.95,45),DARK)
    q(26,'随动缸筒',pipe(ax(-3400),X,40,49,3830),TEAL)
    q(26,'导向套',pipe(ax(-3420),X,28,50,20),DARK)
    q(26,'缸底',cyl(ax(430),X,49,42),TEAL)
    q(26,'缸筒尾轴套',pipe(ax(-3400),X,49,59,14),YELLOW)
    # 缸肩支承在中节横隔板上。穿索孔直径 28 mm，孔与绳径不参与求解。
    wall=union(box((-3416,-97,-152),(16,194,332)),box((-3416,-124.5,-63),(16,249,151)))
    wall=cut(wall,cyl(ax(-3417),X,50,18))
    for y in (66.,-66.):wall=cut(wall,cyl((-3417,y,104.),X,14.,18))
    q(26,'随动缸座',wall,DARK)
    # 刚性安装座，负载按运动体等效质量计入。

    if not ropes:return
    q(25,'起始端锚座横梁',box((-3810,-85,57),(52,170,70)),BLUE)
    q(26,'伸出轮叉梁',box((472,-38,-14),(262,76,56)),TEAL)
    for i,path in enumerate(ROUTES,1):
        ai,aj,p,d,r=layout(path)
        name=path[0]
        # 钢索节圆为 r，槽底半径 r-5，最大外缘为 r+6。
        disk=pipe(p-5.5*d,d,14.,r-5.,11.)
        u=np.cross(d,X)
        for h in np.arange(6)*math.pi/3:
            disk=cut(disk,cyl(p+(.595*r)*(math.cos(h)*X+math.sin(h)*u)-7*d,d,.174*r,14))
        q(26,name+'滑轮',disk,YELLOW if i<3 else ORANGE)
        for j,side in enumerate(['外','内']):
            q(26,name+side+'挡圈',pipe(p+(5.5 if j else -8.)*d,d,r-21.,r+6.,2.5),YELLOW if i<3 else ORANGE)
        q(26,name+'轮轴',cyl(p-(28 if i<3 else 25)*d,d,14,56 if i<3 else 50),DARK)
        if i<3:
            q(25,name+'固定绳座',box((-3758,ai[1]-14,ai[2]-16),(98,28,32)),RED)
            q(27,name+'末节绳座',box((aj[0]-75,aj[1]-14,aj[2]-16),(75,28,32)),BLUE)
            q(27,name+'座板',box((aj[0]-80,80 if i==1 else -98.5,aj[2]-20),(86,18.5,40)),BLUE)
        else:
            # 回缩轮的支架是包络示意。保留轴后支点和二节臂尾部安装位置。
            q(26,name+'托梁',cut(box((p[0]-25,p[1]-21,p[2]-25),(379,42,13)),cyl(p-26*Z,Z,14.,16.)),BLUE)
            q(25,name+'前端绳夹',box((ai[0],129.5+3.5 if i==3 else -147.5,ai[2]-15),(100,14.5,30)),RED)
            q(27,name+'尾端绳夹',box((aj[0],-120 if i==3 else 102.3,aj[2]-13),(66,17.7,22)),AZURE)
def stand(ropes=True):
    a=Assembly()
    q=a.push
    # 纵剖示教架仅保留部分侧板，保留轴向范围和滑轮安装站位。
    q(25,'外节下梁',box((-3954,-153,-227),(7354,306,11)),DARK)
    q(25,'外节后侧梁',box((-3954,147.5,-216),(7354,11,448)),GRAY)
    q(25,'外节上缘',box((-3954,-59,221),(7354,206.5,11)),GRAY)
    q(25,'外节尾板',box((-3954,-158.5,-216),(20,306,436)),DARK)
    q(25,'外节近侧纵梁',box((-3934,-158.5,-216),(7334,11,38)),BLUE)
    q(25,'外节近侧立板',box((-3934,-158.5,-178),(175,11,398)),GRAY)
    q(25,'外节前锚立板',box((2540,-158.5,-178),(226,11,398)),BLUE)
    for x in [-3350,2610]:
        q(25,'台架支承',box((x,-171,-346),(220,342,119)),BLUE)
        q(25,'台架底座',box((x-62,-400,-377),(344,800,31)),DARK)
        for y in (-310,310):q(25,'地脚螺钉',cyl((x+110,y,-346),Z,31,24),SILVER)
    q(26,'中节下梁',box((-3635,-134,-185),(7225,263,9)),BLUE)
    q(26,'中节后侧梁',box((-3635,124.5,-176),(7225,7,378)),BLUE)
    q(26,'中节上缘',box((-3635,29,202),(7225,102.5,9)),AZURE)
    q(26,'中节近侧立板',box((-3570,-131.5,-176),(205,7,365)),BLUE)
    for x in [-3470,3280]:
        q(26,'中节支承滑块',box((x,-60,-216),(142,120,31)),YELLOW)
    if ropes:
        q(27,'末节下梁',box((-3382,-108,-158),(7455,216,6)),TEAL)
        q(27,'末节后侧梁',box((-3382,98.5,-152),(7455,3.8,326)),TEAL)
        q(27,'末节上缘',box((-3382,46,174),(7455,56.3,8)),TEAL)
        q(27,'末节近侧耳板',box((-3382,-102.3,-152),(305,3.8,326)),TEAL)
        q(27,'末节端板',box((4073,-115,-177),(51,230,359)),BLUE)
        for x in [-3330,3085]:q(27,'末节支承滑块',box((x,-60,-176),(142,120,18)),SILVER)
        q(27,'模拟负载销座',cut(box((4124,-123,-88),(152,246,176)),cyl((4200,-125,0),Y,41,250)),ORANGE)
        q(27,'负载销轴',cyl((4200,-183,0),Y,41,366),SILVER)
    add_gear(a,ropes)
    # 把总成转换到实际导轨方向与装配原点。
    a.parts=[(owner,name,transform(s,B.T,O),c) for owner,name,s,c in a.parts]
    return a
if __name__=='__main__':
    for b in (False,True):
        tag='三节臂剖视传动台架' if b else '伸缩缸带载台架'
        path=YOKE/(tag+'.step')
        a=stand(b);g=a.save(path)
        write(WORK/(tag+'.json'),g)
        print(tag,len(g['parts']))
