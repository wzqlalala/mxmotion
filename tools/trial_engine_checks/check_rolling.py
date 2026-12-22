"""23 号定高滚动的独立核算。由原始高程、轮心运动和输入系数重建接地载荷，并复读界面导出。"""
from argparse import ArgumentParser
from bisect import bisect_right
from pathlib import Path
import csv
import json
import math
from math import  hypot, radians, tanh, atan2, asin


def read(path):
    with path.open(encoding='utf-8-sig',newline='') as stream:
        return list(csv.DictReader(stream))


def vector(rows, key):
    return tuple(float(rows[key+c]) for c in 'XYZ')


def dot(a,b):
    return sum(x*y for x,y in zip(a,b))


def cross(a,b):
    return tuple(a[i-2]*b[i-1]-a[i-1]*b[i-2] for i in range(3))


def total(*parts):
    return tuple(sum(row) for row in zip(*parts))


def scale(a,m):
    return tuple(x*m for x in a)


def compare(result,panels,example,other,output):
    model=json.loads((example/'rolling-road.motion.json').read_text(encoding='utf-8-sig'))
    tire,road=model['pluginExtensions']['vehicle']['entities']
    p=tire['params']
    assert tire['primaryBodyId']==2 and road['id']==p['roadId']
    scenario=model['motionData']['scenarios'][0]
    assert p['verticalDampingNsmm']==0 and not scenario.get('usePreset',True)
    assert scenario['integratorType']=='EULER_IMPLICIT' and scenario['stepSize']==.002
    coords=read(example/'rolling-road-grid.csv')
    points={(float(r['x_mm']),float(r['y_mm'])):float(r['z_mm']) for r in coords}
    xs=sorted({x for x,_ in points})
    ys=sorted({y for _,y in points})
    assert len(coords)==len(points)==len(xs)*len(ys)==707
    assert {(x,y):z for x,y,z in road['params']['samples']}==points
    worst={}
    def check(label,x,y,limit):
        error=math.dist(x,y) if isinstance(x,(tuple,list)) else abs(x-y)
        assert math.isfinite(error) and error<=limit,(label,error,limit,x,y)
        worst[label]=max(worst.get(label,0),error)
    def height(x):
        i=min(len(xs)-2,max(0,bisect_right(xs,x)-1))
        slope=(points[xs[i+1],0]-points[xs[i],0])/(xs[i+1]-xs[i])
        return points[xs[i],0]+(x-xs[i])*slope,slope
    grade=.0125
    for key in ('grid','sine'):
        samples=read(panels/f'road-{key}.csv')
        assert len(samples)==(707 if key=='grid' else 965)
        for i,item in enumerate(samples):
            x,y,z=map(float,(item['station_mm'],item['lateral_mm'],item['height_mm']))
            if key=='grid':
                assert (x,y)==(xs[i%len(xs)],ys[i//len(xs)])
                expected=points[x,y];dz=height(x)[1];dy=grade
                check('横坡高程 mm',z,height(x)[0]+grade*y,1e-7)
            else:
                k=math.pi/500.
                expected=18*math.sin(k*x);dz=18*k*math.cos(k*x);dy=0.
            check(key+' 高程 mm',z,expected,1e-10)
            check(key+' 世界坐标 mm',tuple(float(item['world_'+a+'_mm']) for a in 'xyz'),(x,y,z),1e-10)
            check(key+' 道面法向',tuple(float(item['n'+a]) for a in 'xyz'),
                  scale((-dz,-dy,1),1/hypot(1,dz,dy)),2e-9)
        if other:
            ref=read(other/('rolling-road-samples.csv' if key=='grid' else 'road-sine.csv'))
            assert len(ref)==len(samples)
            for a,b in zip(samples,ref):
                for c in a: check('配套道面表 '+key,float(a[c]),float(b[c]),1e-10)
    rows=read(result/'23.csv')
    assert len(rows)==601
    fields={name.rsplit('(',1)[-1][:-1]:name for name in rows[0] if name.endswith(')')}
    output_keys=[k for k in fields if k.startswith('tires/1/')]
    assert len(output_keys)==42
    flags=read(result/'marks-23.csv')
    marks={(int(r['帧']),r['通道']):r for r in flags}
    assert len(marks)==len(flags)==1803 and len({r['运行编号'] for r in flags})==1
    if other:
        ref=read(other/'rolling-road-force.csv')
        linked={(int(r['帧']),r['通道']):r for r in read(other/'rolling-road-annotations.csv')}
        assert len(ref)==601 and linked.keys()==marks.keys()
        shared={name.rsplit('(',1)[-1][:-1]:name for name in ref[0] if name.endswith(')')}
    proof=[]
    transitions=0
    steady=0
    # 本练习不转向，车轮自转轴始终为世界 Y。没有输入额外的转向弹性矩。
    assert p['steeringAxis']==[0,0,1] and not p.get('twistCurve')
    for i,line in enumerate(rows):
        t=float(line['时间 [s]'])
        check('帧时刻 s',t,.002*i,1e-13)
        def q(field):return float(line[fields[field]])
        def wheel(field):return q(f'tires/1/{field}/0')
        values={field.split('/')[2]:q(field) for field in output_keys}
        assert all(map(math.isfinite,values.values()))
        xyz=tuple(q(f'bodies/2/Position/{j}') for j in range(3))
        vel=tuple(q(f'bodies/2/Velocity/{j}') for j in range(3))
        omega=radians(q('bodies/2/AngularVelocity/1'))
        u=max(0.,min(1.,(t-.06)/1.08))
        x=-1035+2070*u*u*(3-2*u)
        check('定高滑台驱动 mm',xyz,(x,0.,315.),2e-6)
        # 将横坡独立处理为已知常数。沿程线性插值求基准切面，轮轴始终平行 Y。
        z,dz=height(xyz[0])
        n=scale((-dz,-grade,1.),1/hypot(1.,dz,grade))
        forward=scale((1.,0.,dz),1/hypot(1.,dz))
        lateral=cross(n,forward)
        basis=(forward,lateral,n)
        arm_length=(315.-z)/hypot(1.,dz)
        arm=scale((dz,0.,-1.),arm_length/hypot(1.,dz))
        point=total(xyz,arm)
        compression=(p['unloadedRadiusMm']-arm_length)*hypot(n[0],n[2])
        normal=p['verticalStiffnessNmm']*compression
        vx,vy=dot(vel,forward),dot(vel,lateral)
        v0=p['regularizationMmS']
        speed2=vx**2+vy**2
        fraction=speed2/(speed2+v0**2)
        rolling=omega*arm_length
        slip=(rolling-vx)/max(abs(rolling),abs(vx),v0)
        camber=asin(n[1])
        side=atan2(vy,max(abs(vx),v0))
        fx=p['longitudinalStiffN']*slip
        fy=p['camberStiffNRad']*camber*fraction-p['corneringStiffNRad']*side
        limit=p['frictionScale']*road['params']['frictionMu']*normal
        factor=min(1.,limit/max(1.e-20,hypot(fx,fy)))
        f=(fx*factor,fy*factor,normal)
        # 由作用线重建回正矩。拖距指向行进后方，纵向速度在过渡区内时力臂连续趋零。
        longitudinal=max(-1.,min(1.,vx/v0))
        offset=(-p['trailMm']*longitudinal*fraction,0.,0.)
        mz=cross(offset,f)[2]
        # 接触斑的剩余摩擦能力限制绕法向的力矩。先核对本练习没有触及此上限。
        radius=p['patchRadiusMm']
        assert hypot(f[0],f[1],mz/radius)<=limit+1.e-8
        transitions+=int(1.e-4<abs(longitudinal)<.999999)
        steady+=int(abs(longitudinal)==1.)
        m=(-p['overturningNmmRad']*camber,-p['rollingResistance']*normal*arm_length*tanh(rolling/v0),mz)
        assert hypot(*f[:2])<=limit+1.e-8 and wheel('Contact')==1
        check('法向压缩量 mm',wheel('Deflection'),compression,1e-8)
        check('接地坐标 mm',point,vector(values,'Point'),1e-7)
        for vec,key in zip(basis,('Forward','Lateral','Normal')):
            check('局部基向量',vec,vector(values,key),1e-8)
        check('接地三向力 N',f,tuple(wheel('F'+a) for a in 'xyz'),1.e-5)
        check('接地力矩 N·mm',m,tuple(wheel('M'+a) for a in 'xyz'),1.e-5)
        world=total(*(scale(axis,v) for axis,v in zip(basis,f)))
        torque=total(*(scale(axis,v) for axis,v in zip(basis,m)))
        check('全局力 N',world,tuple(wheel('WorldF'+a) for a in 'xyz'),1e-5)
        check('全局接地矩 N·mm',torque,tuple(wheel('WorldM'+a) for a in 'xyz'),1.e-4)
        check('轮心合矩 N·mm',total(torque,cross(arm,world)),tuple(wheel('CenterM'+a) for a in 'xyz'),1.e-3)
        for axis,mag,key in zip(basis,f,('Fx','Fy','Fz')):
            name='tires/1/'+key+'/0'
            mark=marks[i+1,name]
            check('标注起点 mm',point,tuple(float(mark[f'A {a} [mm]']) for a in 'XYZ'),1e-7)
            check('标注矢量 N',scale(axis,mag),tuple(float(mark[f'F{a} [N]']) for a in 'xyz'),1.e-5)
            if other:
                for col in ['时间 [s]','数值']+[f'A {a} [mm]' for a in 'XYZ']+[f'F{a} [N]' for a in 'xyz']:
                    check('配套标注 1803 行',float(mark[col]),float(linked[i+1,name][col]),1e-8)
        if other:
            for key in output_keys:
                left,right=q(key),float(ref[i][shared[key]])
                if not math.isfinite(right) or abs(left-right)>1e-7:
                    raise AssertionError(f"配套轮胎数据不同，第 {i+1} 帧，{t:g} s，{key}，{left:.12g} 与 {right:.12g}")
                check('配套轮胎通道 42 项',left,right,1e-7)
        proof.append((i+1,t,x,z,wheel('Fz'),normal,wheel('Fx'),f[0],wheel('Fy'),f[1],hypot(*world)))
    assert transitions>0 and steady>0
    print(f'低速过渡 {transitions} 帧，稳定拖距 {steady} 帧')
    if output:
        output.mkdir(exist_ok=True,parents=True)
        with (output/'滚动台架601帧.csv').open('w',encoding='utf-8-sig',newline='') as file:
            csv.writer(file).writerows([['帧','时间 s','轮心X mm','原始纵向剖面高程 mm','法向力 N','独立法向力 N',
                                          '纵向力 N','独立纵向力 N','侧向力 N','独立侧向力 N','合力 N'],*proof])
        (output/'滚动台架误差.json').write_text(json.dumps(worst,indent=2,ensure_ascii=False),encoding='utf-8')
    print(json.dumps(worst,ensure_ascii=False,indent=2))


if __name__=='__main__':
    parser=ArgumentParser()
    parser.add_argument('result',type=Path)
    parser.add_argument('panels',type=Path)
    parser.add_argument('--example',type=Path,default=Path('docs/examples/measurement'))
    parser.add_argument('--other',type=Path)
    parser.add_argument('--out',type=Path,dest='output')
    compare(**vars(parser.parse_args()))
