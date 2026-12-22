"""单轮用牛顿-欧拉平面自由体、二倍率用竖直力与两个轮轴角动量独立积分。"""
from results import *
from math import pi,sqrt,acos,atan2,cos,sin,hypot,exp,tanh
from scipy.integrate import solve_ivp,cumulative_trapezoid
from scipy.interpolate import PchipInterpolator
G=9.80665
def command(i,t):
    if i in (2,3): return 0.,0.
    q=-600. if i==1 else -1200.
    # 这两段收放前后都有平台，两端斜率均为零，保形三次插值可直接展开。
    if t<.2:return 0.,0.
    if t<=1.4:a,d,v0,y=.2,1.2,0.,q
    elif t<1.9:return q,0.
    elif t<=2.9:a,d,v0,y=1.9,1.,q,-q/2
    else:return q/2,0.
    u=(t-a)/d
    return v0+y*u*u*(3-2*u),y*6*u*(1-u)/d
class Hoist:
    def __init__(self,i,d):
        self.i=i
        c=d['motionData']['pulleyCables'][0]
        self.k=c['stiffness']
        self.c=c['damping']
        self.mu=c['pulleys'][0]['frictionCoeff']
        self.width=c['engagementWidth']
        self.m=200.
        self.r=110.
        self.I=55000.
        self.Ip=11200000.
        self.offset=360.
        self.drop=1660.
        self.e0=-12. if i==3 else self.m*G/(self.k*(2. if i>3 else 1.))
    def pull(self,e,ed):
        if e<=0.:return 0.
        u=min(1.,e/self.width)
        return max(0.,self.k*e+self.c*ed*u*u*(3.-2.*u))
    def evaluate(self,t,y,forces=False):
        payout,rate=command(self.i,t)
        g=G*1000.
        r=self.r
        if self.i<=3:
            x,z,phi,u,w,omega=y
            d=self.offset
            a=x+d*sin(phi)+r
            b=z+d*(cos(phi)-1.)-self.drop
            length=hypot(a,b)
            theta=atan2(b,a)+acos(r/length)
            straight=sqrt(length*length-r*r)
            dev=straight-self.drop-r*theta
            stretch=self.e0+dev-payout
            stretchrate=(u+omega*d*cos(phi))*sin(theta)-(w-omega*d*sin(phi))*cos(theta)-rate
            T=self.pull(stretch,stretchrate)
            if forces:return T,T,T,stretch,stretchrate
            return u,w,omega,-1000.*T*sin(theta)/self.m,1000.*T*cos(theta)/self.m-g,-1000.*T*d*sin(phi+theta)/self.Ip
        z,v,w1,w2=y
        strain=self.e0-2*z-payout
        ds=-2*v-rate
        base=self.pull(strain,ds)
        A=B=C=base
        if self.i>=5:
            # 一横两竖，等效接触分界位于各包角弧长中点。带符号轮速均以 +Y 为正。
            first=1140.+pi*r/4
            second=self.drop-z+3*pi*r/4
            third=self.drop-z+pi*r/2
            length=first+second+third
            u=rate+ds*first/length-r*w1
            v2=rate+ds*(first+second)/length+v+r*w2
            ab=exp(.5*pi*self.mu*tanh(u/2))
            bc=exp(pi*self.mu*tanh(v2/2))
            A=base*length/(first+second*ab+third*ab*bc)
            B=A*ab;C=B*bc
        if forces:return A,B,C,strain,ds
        return v,1000.*(B+C)/self.m-g,(B-A)*1000.*r/self.I if self.i==6 else 0.,(B-C)*1000.*r/self.I if self.i==6 else 0.
    def solve(self,t):
        initial=[0.,0.,0.,560. if self.i==2 else 0.,0.,0.] if self.i<=3 else [0.,0.,0.,0.]
        # 分段接入制动、下放和初次张紧事件。滚动工况的摩擦正则化形成亚毫秒时间尺度。
        cuts=[a for a in ((.2,1.4,1.9,2.9) if self.i not in (2,3) else ((sqrt(24/(G*1000)),) if self.i==3 else ())) if a<t[-1]]
        y=[]
        a=0.
        for b in cuts+[float(t[-1])]:
            ans=solve_ivp(self.evaluate,(a,b),initial,method='Radau' if self.i in (5,6) else 'DOP853',
                          max_step=.002 if self.i!=3 else .0002,rtol=2e-10,atol=1e-10,dense_output=True)
            if not ans.success:raise ValueError(ans.message)
            seg=t[(t>=a if a==0 else t>a)&(t<=b)]
            if len(seg):y.append(ans.sol(seg).T)
            initial=ans.y[:,-1];a=b
        y=np.vstack(y)
        F=np.array([self.evaluate(q,z,True) for q,z in zip(t,y)])
        return y,F
def nrms(a,b):
    scale=np.max(np.abs(b))
    return float(np.sqrt(np.mean((a-b)**2))/scale) if scale>1e-7 else float(np.max(abs(a-b)))
def check(run,end,i,dest=None,no=None):
    r=load(run,end,i if no is None else no)
    t=r.t
    d=read(Path(r.manifest()['file']))
    sc=d['motionData']['scenarios'][0]
    assert abs(t[-1]-sc['endTime'])<1e-9,(i,t[-1])
    it=Hoist(i,d)
    y,fs=it.solve(t)
    pc=lambda key:r['pulleyCables/1/'+key]
    move=r.poses[1][:,:3]-r.poses[1][0,:3]
    z=move[:,2]
    v=r.poses[1][:,9]
    x=move[:,0]
    F=pc('SpanTension_1')
    T=pc('SpanTension_2')
    out=dict(tEnd=float(t[-1]),frames=len(t),step=float(t[1]),tension0=float(F[0]),tensionPeak=float(F.max()),travel=float(z.max()),
             zMin=float(z.min()),xAbs=float(abs(x).max()),tPeak=float(t[np.argmax(F)]),zEnd=float(z[-1]),tEndN=float(F[-1]))
    fi=fs[:,0]
    zi=y[:,1] if i<=3 else y[:,0]
    vi=y[:,4] if i<=3 else y[:,1]
    out.update(fRefPeak=float(fi.max()),peakErr=float(abs(F.max()-fi.max())/fi.max()),dx=float(np.max(abs(z-zi))),dzRms=nrms(z,zi),
               vRms=nrms(v,vi),fRms=nrms(F,fi),peakRefTime=float(t[np.argmax(fi)]),endSpeed=float(v[-1]))
    if i==2:
        out.update(swayRms=nrms(x,y[:,0]),swayRef=float(abs(y[:,0]).max()),swayMaxDiff=float(abs(x-y[:,0]).max()))
    if i==3:
        j=np.flatnonzero(F>0.)[0]
        out.update(firstContact=float(t[j]),freeFall=sqrt(24/(G*1000)),impulse=float(np.trapezoid(F,t)),
                   impulseErr=float(abs(np.trapezoid(F-fi,t)/np.trapezoid(fi,t))))
    W=pc('WinchPower') if i not in [2,3] else np.zeros_like(t)
    L=pc('PulleyLoss_1')+(pc('PulleyLoss_2')if i>=4 else 0.)
    D=pc('CableDampingLoss')
    integ=lambda a:cumulative_trapezoid(a,t,initial=0.)
    V=r.poses[1][:,7:10]
    E=.5e-6*200.*np.sum(V*V,axis=1)+200.*G*z*.001+pc('CableElasticEnergy')
    eq=pc('AnchorForceI')+pc('AnchorForceJ')+pc('PulleyReaction_1')
    if i<=3:
        E+=.5e-6*it.Ip*np.radians(r.poses[1][:,11])**2
    else:
        A=pc('PulleyReaction_2')
        eq+=A
        C=pc('SpanTension_3')
        out.update(f2Rms=nrms(T,fs[:,1]),f3Rms=nrms(C,fs[:,2]),axialBalance=float(abs(A[:,2]-T-C).max()),
                   blockPeak=float(A[:,2].max()),maxTensionDiff=float(abs(F-C).max()),turn2=float(pc('WrapAngle_2')[0]))
    if i==6:
        for k in [2,3]:E+=.5e-6*it.I*np.radians(r.poses[k][:,11])**2
        out.update(omega1Rms=nrms(np.radians(r.poses[2][:,11]),y[:,2]),omega2Rms=nrms(np.radians(r.poses[3][:,11]),y[:,3]),
                   maxSlip1=float(abs(pc('PulleySlip_1')).max()),maxSlip2=float(abs(pc('PulleySlip_2')).max()))
    deltaE=E-E[0];wIn=integ(W);wOut=integ(D+L)
    balance=deltaE-wIn+wOut
    scale=max(np.ptp(wIn),float(abs(deltaE).max()),float(abs(pc('CableElasticEnergy')).max()),.5*200.*(V[0]@V[0])*1e-6,float(abs(z).max())*200*G*.001)
    out.update(forceClosure=float(np.linalg.norm(eq,axis=1).max()),lossFriction=float(integ(L)[-1]),lossDamper=float(integ(D)[-1]),
               work=float(wIn[-1]),workScale=float(scale),energyMaxErr=float(abs(balance).max()/scale),
               energyErr=float(abs(balance[-1])/scale),powerPeak=float(W.max()),powerMin=float(W.min()))
    if dest:
        dest.mkdir(exist_ok=True,parents=True)
        cols={'t_s':t,'x_mm':x,'z_travel_mm':z,'reference_z_mm':zi,'vz_mm_s':v,'reference_vz_mm_s':vi,
              'T1_N':F,'T1_ref_N':fi,'T2_N':T,'T2_ref_N':fs[:,1]}
        if i==2:cols.update(reference_x_mm=y[:,0],angle_rad=y[:,2])
        if i>=4:cols.update(T3_N=C,T3_ref_N=fs[:,2])
        if i not in [2,3]:cols.update(payout_mm=pc('CablePayout'),payout_mm_s=pc('CablePayoutRate'),drumTorqueNm=F*.11)
        cols.update(power_W=W,damping_W=D,friction_W=L,work_J=wIn,deltaEnergy_J=deltaE,loss_J=wOut,balance_J=balance)
        for k in range(1,3 if i>=4 else 2):
            for j,axis in enumerate('xyz'):cols[f'wheel{k}_{axis}_N']=pc('PulleyReaction_'+str(k))[:,j]
            for name in ['PulleySlip','PulleyLoss','WrapAngle']:
                cols[f'{name}_{k}']=pc(name+'_'+str(k))
            if i==6:cols[f'omega{k}_deg_s']=r.poses[k+1][:,11]
        np.savetxt(dest/f'H{i:02d}.csv',np.array(list(cols.values())).T,delimiter=',',comments='',fmt='%.11g',header=','.join(cols))
    return out
if __name__=='__main__':
    run=sys.argv[1]
    end=sys.argv[2] if len(sys.argv)>2 else 'next'
    res={}
    for i in range(1,7):
        a=check(run,end,i,WORK/'checks'/run/end)
        res[str(i)]=a
        print(i,' '.join(f'{k}={a[k]:.4g}' for k in ['tensionPeak','fRefPeak','dzRms','fRms','energyMaxErr','lossFriction','vRms','swayRms','peakErr','impulseErr','maxSlip1']if k in a))
        write(WORK/'checks'/run/(end+'.json'),res)
