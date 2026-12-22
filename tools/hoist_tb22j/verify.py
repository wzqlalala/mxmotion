"""校核两端真实归档，所有读数取自对应程序。力为 N，长度 mm，压力 MPa。"""
from results import *
from inspect_step import U
from scipy.integrate import cumulative_trapezoid
import gc
PUB=CASE/'05_复算记录'
END=('main','next')
def peak(a):
    return float(np.abs(a).max())
def check_case(r,d):
    m=d['motionData']
    s=m['scenarios'][0]
    assert r.manifest()['sha256']==sha(Path(r.manifest()['file']))
    assert len(r.t)==round(s['endTime']/s['stepSize'])+1 and abs(r.t[-1]-s['endTime'])<1.e-9
    assert all(np.isfinite(x).all() and len(x)==len(r.t)for x in [*r.data.values(),*r.poses.values(),*r.js.values()])
    for q in s['curveRequests']:
        key=f"{q['sourceType']}/{q['sourceId']}/{q['variable']}"
        assert key in r.data and r.data[key].shape[1]>q['component'],key
    for k in r.data:
        if '/MinTension' in k:assert min(r[k])>=0.
    return dict(frames=len(r.t),tEnd=float(r.t[-1]),channels=len(r.data),columns=sum(x.shape[1]for x in r.data.values()))
def validate_t(r,d,tag):
    m=d['motionData']
    q=r['joints/29/Coordinate'];v=r['joints/29/Rate']
    A,B=[r['hydraulicCylinders/6/Pressure'+k]for k in 'AB']
    F=r['hydraulicCylinders/6/Force']
    force=(A*80**2-B*(80**2-55**2))*np.pi/4.-12.*v
    out=dict(stroke=float(max(q)),endStrokeMm=float(q[-1]),pressureMin=float(min(min(A),min(B))),forceErr=peak(F-force),loadPeak=peak(F))
    assert out['forceErr']<1.e-6 and out['pressureMin']>0. and 3499<out['stroke']<3502
    assert not any(j.get('targetJointId')in(29,30)for j in m.get('drives',[])) and not m.get('couplings')
    cols=dict(t_s=r.t,q29_mm=q,v29_mm_s=v,force_N=F,pA_MPa=A,pB_MPa=B,valve=r['hydraulicComponents/14/ControlSignal'])
    if tag!='T01':
        z=r['joints/30/Coordinate'];delta=q-z
        cols.update(q30_mm=z,total_mm=z+q,delta_mm=delta)
        u=r['pulleyCables/1/AnchorForceI']
        if tag.startswith('V'):u=u/np.linalg.norm(u,axis=1)[:,None]
        else:u=np.tile(U,(len(q),1))
        dot=lambda w:np.sum(w*u,axis=1)
        load2,load3=F.copy(),np.zeros_like(q)
        loss=np.zeros_like(q)
        tot=[];carrier=[];closure=[];direction=[];le=[]
        for i in (1,2,3,4):
            c=lambda s:r[f'pulleyCables/{i}/'+s]
            ti=c('SpanTension_1');tj=c('SpanTension_2');g=c('PulleyReaction_1')
            sg=1 if i<=2 else -1
            cols['T%d_I_N'%i]=ti;cols['T%d_J_N'%i]=tj
            cols['R%d_axial_N'%i]=dot(g)
            le.append(peak(c('TotalLength')-c('TotalLength')[0]-sg*delta))
            load2+=dot(g);load3+=dot(c('AnchorForceJ'))
            closure.append(peak(c('AnchorForceI')+g+c('AnchorForceJ')))
            direction.append(peak(dot(g)+sg*(ti+tj)))
            tot.extend([ti,tj]);carrier.append(np.linalg.norm(g,axis=1))
            loss+=c('PulleyLoss_1')
        out.update(endQ2=float(q[-1]),endQ3=float(z[-1]),totalMax=float(max(q+z)),endSum=float(q[-1]+z[-1]),errorMax=peak(delta),
            peakQ2=float(max(q)),peakQ3=float(max(z)),loN=float(np.min(tot)),hiN=float(np.max(tot)),hubN=float(np.max(carrier)),
            looseFrames=int(np.count_nonzero(np.min(tot,axis=0)<=1e-8)),lossJ=float(np.trapezoid(loss,r.t)),
            carrierErr=max(direction),lengthErr=max(le),closure=max(closure))
        cols['loss_W']=loss
        if tag.startswith('T'):
            assert abs(q[-1])<1. and min(q)>-1.
            for num,mass,loadx in [(26,480.,load2),(27,901.,load3)]:
                acc=r[f'bodies/{num}/Acceleration']@U/1000.
                res=loadx-mass*9.80665*U[2]-mass*acc
                out[f'balance{num}_N']=peak(res[1:])
            assert out['carrierErr']<1e-3 and out['lengthErr']<1e-3
        else:
            post=r.t>=12.
            assert abs(q[-1]-3500.)<1. and min(q)>-12. and max(q)<3520. and min(z)>-12. and max(z)<3520.
            assert out['loN']>0 and out['errorMax']<5.
            arms=np.linalg.norm(r['joints/35/Position']-r['joints/36/Position'],axis=1)
            wheels=[]
            for k in range(1,5):
                f=r[f'tires/{k}/Fz'];cols[f'wheel{k}_N']=f;wheels.append(f)
            wheelmin=float(np.min(np.array(wheels)[:,post]))
            pb=r.poses[36][:,:3]
            out.update(fzMinPark=wheelmin,parkedX=float(r.poses[3][-1,0]),zPlatform=float(pb[-1,2]),
                pitchSpanError=peak(arms-arms[0]),swing=float(r['joints/14/Coordinate'][-1]),rollLock=peak(r['joints/1/Coordinate'][post]),
                pAllMin=float(min(r[k].min()for k in r.data if k.startswith('hydraulicCylinders/')and 'Pressure'in k)),
                pAllMax=float(max(r[k].max()for k in r.data if k.startswith('hydraulicCylinders/')and 'Pressure'in k)),
                noncontact=[int(np.count_nonzero(w<1e-8)) for w in wheels])
            cols.update(platformX_mm=pb[:,0],platformY_mm=pb[:,1],platformZ_mm=pb[:,2],slew_deg=r['joints/14/Coordinate'],
                        frontAxle_deg=r['joints/1/Coordinate'],axleHold_Nmm=r['springs/2/SignedForce'],flySpan_mm=arms)
            assert wheelmin>0. and out['pAllMin']>0. and out['pitchSpanError']<.1 and abs(out['swing']-50)<.05
            if tag=='V01':
                assert r.reduced and len(r.freq)==6 and len(r.cells)==4313
                out['freqHz']=r.freq.tolist()
                out['modalMax']=peak(r['autoFlexBodies/1/ModalCoordinates'])
                assert out['modalMax']>1e-9
    return cols,out
def runone(tag,run,num):
    both={};rep={};cols={}
    for e in END:
        r=load(run,e,num,flex=tag=='V01')
        both[e]=r
        src=Path(r.manifest()['file'])
        d=read(src)
        assert sha(src.parent/r.manifest()['step'])==r.manifest()['stepSha256']
        out=check_case(r,d)
        (PUB/e).mkdir(parents=True,exist_ok=True)
        if tag[0]=='H':
            fine = load('hht03', e, num)
            assert fine.manifest()['stepSha256'] == r.manifest()['stepSha256']
            refined = read(Path(fine.manifest()['file']))
            check_case(fine, refined)
            refined['motionData']['scenarios'][0]['stepSize'] *= 2
            assert d == refined
            del fine
            a=read(WORK/'checks'/run/(e+'.json'))[str(num)]
            b=read(WORK/'checks/hht03'/(e+'.json'))[str(num)]
            out.update(a)
            assert a['fRms']<.005 and a['dzRms']<.002 and a['peakErr']<.02 and a['energyMaxErr']<.005
            if tag=='H03':assert abs(a['freeFall']-a['firstContact'])<1e-3
            if tag not in ('H03',):assert abs(a['tension0']-1961.33/(1 if num<4 else 2))<.05
            out['halfStepPeak']=b['tensionPeak']
            shutil.copy2(WORK/'checks'/run/e/(tag+'.csv'),PUB/e/(tag+'.csv'))
        else:
            c,vals=validate_t(r,d,tag);cols[e]=c;out.update(vals)
            if tag.startswith('T'):
                fine=load('half01',e,num-6)
                assert fine.manifest()['stepSha256'] == r.manifest()['stepSha256']
                refined = read(Path(fine.manifest()['file']))
                check_case(fine, refined)
                refined['motionData']['scenarios'][0]['stepSize'] *= 2
                assert d == refined
                assert fine.t.size==2*len(r.t)-1
                out['halfStrokeDiff']=peak(fine['joints/29/Coordinate'][::2]-r['joints/29/Coordinate'])
                if tag!='T01':
                    out['halfPeakN']=float(max(max(fine[f'pulleyCables/{i}/MaxTension']) for i in range(1,5)))
                del fine
            np.savetxt(PUB/e/(tag+'.csv'),np.array(list(c.values())).T,header=','.join(c),delimiter=',',comments='',fmt='%.12g')
        rep[e]=out
    a,b=both.values()
    assert a.manifest()['sha256']==b.manifest()['sha256'] and np.allclose(a.t,b.t,atol=1e-10)
    assert a.units==b.units
    rep.update(input=a.manifest()['sha256'],stepSha256=a.manifest()['stepSha256'],maxima={})
    for group,ka,kb in [('channels',a.data,b.data),('poses',a.poses,b.poses),('joints',a.js,b.js)]:
        assert ka.keys()==kb.keys()
        diff=max(((peak(ka[k]-kb[k]),str(k)) for k in ka),default=(0,''))
        rep['maxima'][group]=diff
    if cols:rep['maxima']['reported']={k:peak(cols['main'][k]-cols['next'][k])for k in cols['main']}
    print(tag,'frames',rep['main']['frames'],'max',rep['maxima']['channels'], 'error',rep['main'].get('errorMax'))
    return rep
if __name__=='__main__':
    full={}
    for i in range(1,13):
        k=f'H{i:02d}' if i<=6 else f'T{i-6:02d}' if i<=10 else f'V{i-10:02d}'
        full[k]=runone(k,'final01' if i<=10 else ('finalV3'if i==11 else 'finalV2'),i if i<=10 else 1)
        write(PUB/'复核数据.json',full)
        gc.collect()
