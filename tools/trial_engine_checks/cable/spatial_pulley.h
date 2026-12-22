#pragma once
#include "../check_models.h"
#include "NativeMotionCables.h"
#include "NativePulleyPath.h"

namespace spatial_pulley {
using V=motion::MotionVector<>;
using PulleyPath::pi;
using PulleyPath::compute;

inline QJsonObject point(const V& p){ return {{"x",p.x()},{"y",p.y()},{"z",p.z()}}; }

inline void checks() {
    const V z(0.,0.,1.),o(0.,0.,0.),i(-30.,100.,0.),j(140.,-30.,-120.);
    const auto chain=compute(i,j,{o,V(120.,-30.,-20.)},{z,V(0.,1.,0.)},{30.,20.},{1,1});
    require(chain.error.isEmpty(),chain.error);
    test("正交轮空间公切线", std::abs(chain.totalLengthMm-(320.+25.*pi))<1.e-8 &&
         (chain.tangentOutWorld[0]-V(0.,-30.,0.)).Length()<1.e-8 &&
         (chain.tangentInWorld[1]-V(120.,-30.,0.)).Length()<1.e-8 &&
         std::abs(chain.wrapAngleRad[0]-pi*.5)<1.e-9 && std::abs(chain.wrapAngleRad[1]-pi*.5)<1.e-9,
         QString("总长 %1 mm").arg(chain.totalLengthMm));
    const auto invalid=compute(V(12.,0.,0.),V(120.,0.,0.),{o},{z},{30.},{1});
    test("端点在轮内时提示",invalid.error.contains("首端") && invalid.error.contains("滑轮 1"));
    const auto overlap=compute(i,V(100.,200.,0.),{o,V(49.99,0.,0.)},{z,z},{30.,20.},{1,-1});
    test("相交节圆无法建立内公切线",overlap.error.contains("滑轮 1") && overlap.error.contains("滑轮 2"));
    const auto tilted=compute(i,V(100.,0.,0.),{o},{V(0.,0.,0.)},{30.},{1});
    test("拒绝无效轴向",tilted.error.contains("轴向"));
    const auto guide=compute(V(-3.,-4.,0.),V(0.,0.,12.),{o},{z},{0.},{1});
    test("导向孔允许空间折转",guide.error.isEmpty() && guide.totalLengthMm==17. && guide.wrapAngleRad[0]==0.);
    const auto lifted=compute(V(-100.,-31.,0.),V(100.,-31.,0.),{o},{z},{30.},{1});
    const auto longWay=compute(V(-100.,-31.,0.),V(100.,-31.,0.),{o},{z},{30.},{1},{true});
    test("自动脱离与保持包绕",lifted.error.isEmpty() && lifted.lifted[0] && lifted.totalLengthMm==200. &&
        longWay.error.isEmpty() && !longWay.lifted[0] && longWay.wrapAngleRad[0]>6.);
    const auto big=compute(V(30.,-100.,0.),V(100.,-30.,0.),{o},{z},{30.},{1},{true});
    test("固定绕向保留 270 度大包角",big.error.isEmpty() && std::abs(big.totalLengthMm-200.-45.*pi)<1.e-8);
    const auto released=compute(V(-100.,-31.,0.),V(100.,-31.,0.),{o},{z},{30.},{1},{false},{.01});
    const auto held=compute(V(-100.,-31.,0.),V(100.,-31.,0.),{o},{z},{30.},{1},{true},{.01});
    test("包角过零不增加整圈长度",released.error.isEmpty() && released.lifted[0] && held.error.contains("整圈"));
    for(int sign:{1,-1}) {
        const V a(-100.,-30.*sign,0.), b(100.,-30.*sign,0.);
        double err=0.,errLength=0.;
        std::vector<double> accepted{1.5*pi};
        for (int k=0;k<=1320;++k) {
            const double angle=(k<=540?270+k:1350-k)*pi/180.;
            const V tip=MotionOcc::PulleyPath::rotate(b,z,angle*sign);
            const auto path=compute(a,tip,{o},{z},{30.},{sign},{false},accepted);
            require(path.error.isEmpty(),path.error);
            err=std::max(err,std::abs(path.wrapAngleRad[0]-angle));
            errLength=std::max(errLength,std::abs(path.totalLengthMm-200.-30.*angle));
            accepted=path.wrapAngleRad;
        }
        test(sign==1?"正向两次跨整圈并退回":"反向两次跨整圈并退回",err<1.e-10 && errLength<1.e-8,
             QString("1321 步，最大绳长误差 %1 mm").arg(errLength));
        const auto p=compute(i,V(150.,100.,0.),{o,V(120.,0.,0.)},{z,z},{30.,20.},{1,sign},{true,true});
        const double diff=30.-sign*20.;
        test(sign==1?"异径外公切线":"异径内公切线",p.error.isEmpty() &&
             std::abs(p.spanLengthsMm[1]-std::sqrt(120.*120.-diff*diff))<1.e-9);
    }
}

struct Case {
    V i,j,vi{11.,-7.,13.},vj{-8.,6.,3.};
    std::vector<V> c,a;
    std::vector<V> velocity{{2.,-5.,1.},{-2.,8.,4.}};
    std::vector<V> omega{{.3,-.1,.4},{.1,.2,-.3}};
    std::vector<double> radius{30.,20.};

    // 由预先给定的空间跨、轮轴和包角反推轮心与端点，独立于程序的切点求解。
    Case(double skew, double tilt) {
        const auto u=V(1.,skew,tilt).GetNormalized();
        a={V(0.,0.,1.),V(.2,1.,-.1).GetNormalized()};
        const auto out=Vcross(u,a[0]).GetNormalized(), in=Vcross(u,a[1]).GetNormalized();
        c={V(5.,-6.,5.),V(5.,-6.,5.)+out*30.+u*120.-in*20.};
        const V rI=out*std::cos(1.4)-Vcross(a[0],out)*std::sin(1.4);
        const V rJ=in*std::cos(1.2)+Vcross(a[1],in)*std::sin(1.2);
        i=c[0]+rI*30.-Vcross(a[0],rI)*100.-a[0]*13.;
        j=c[1]+rJ*20.+Vcross(a[1],rJ)*75.-a[1]*10.;
    }

    PulleyPath::Path evaluate(double dt) const {
        auto centers=c, axes=a;
        for(int k=0;k<2;++k) {
            centers[k]+=velocity[k]*dt;
            axes[k]=(a[k]+Vcross(omega[k],a[k])*dt).GetNormalized();
        }
        auto g=compute(i+vi*dt,j+vj*dt,centers,axes,radius,{1,1},{true,true});
        require(g.error.isEmpty(),g.error);
        return g;
    }

    double differential() const {
        constexpr double h=1.e-5;
        return (evaluate(h).totalLengthMm-evaluate(-h).totalLengthMm)/(2.*h);
    }

    double analytical() const {
        const auto g=evaluate(0.);
        const V zero(0.,0.,0.);
        double value=0.;
        for(const auto& s:g.spans) {
            const auto l=s.left,r=s.right;
            const auto U=l<0 ? vi : velocity[l]+Vcross(omega[l],s.start-c[l]);
            const auto W=r==2 ? vj : velocity[r]+Vcross(omega[r],s.end-c[r]);
            value+=s.rate(U,W,l<0?zero:omega[l],r==2?zero:omega[r]);
        }
        return value;
    }
};

inline void validateGeometry() {
    double rateError=0., arcError=0., lengthError=0.;
    int count=0;
    for(int a=-4;a<=4;++a)for(int b=-4;b<=4;++b) {
        Case item(.12*a,.12*b);
        auto p=item.evaluate(0.);
        const double expected=std::hypot(100.,13.)+std::hypot(75.,10.)+120.+30.*1.4+20.*1.2;
        rateError=std::max(rateError,std::abs(item.differential()-item.analytical()));
        arcError=std::max({arcError,std::abs(p.wrapAngleRad[0]-1.4),std::abs(p.wrapAngleRad[1]-1.2)});
        lengthError=std::max(lengthError,std::abs(p.totalLengthMm-expected));
        ++count;
    }
    test("空间双轮切点及包角",count==81 && lengthError<1.e-8 && arcError<1.e-8,
         QString("%1 组 绳长差 %2 mm 包角差 %3 rad").arg(count).arg(lengthError).arg(arcError));
    test("空间绳长变化率和虚位移差分",count==81 && rateError<1.e-6,
         QString("最大差 %1 mm/s").arg(rateError));
}

inline void virtualWork(bool friction) {
    Case example(.3,.25);
    const auto path=example.evaluate(0.);
    Doc doc;
    const auto body = [&](int id,V center,V velocity,V omega) {
        put(doc,"bodies",{{"id",id},{"name",QString("运动体 %1").arg(id)},{"mass",1.},
            {"inertia",QJsonArray{500.,500.,500.,0.,0.,0.}},{"centerOfMass",point(center)},
            {"initialVelocity",point(velocity)},{"initialAngularVelocity",point(omega*(180./pi))}});
    };
    const V zero(0.,0.,0.);
    body(1,example.i,example.vi,zero);
    body(2,example.j,example.vj,zero);
    QJsonArray wheels;
    for (int k=0;k<2;++k) {
        body(3+k,example.c[k],example.velocity[k],example.omega[k]);
        wheels.append(QJsonObject{{"bodyId",3+k},{"center",point(example.c[k])},{"axis",point(example.a[k])},
            {"radius",example.radius[k]},{"wrapSide",1},{"frictionCoeff",.25},{"keepWrap",true}});
    }
    put(doc,"pulleyCables",{{"id",1},{"name","空间导向拉索"},{"bodyIId",1},{"bodyJId",2},{"localI",point(example.i)},
        {"localJ",point(example.j)},{"pulleys",wheels},{"preloadMode","FreeLength"},
        {"freeLength",path.totalLengthMm-4.},{"stiffness",10.},{"damping",.02},
        {"tensionMode",friction?"CapstanFriction":"EqualTension"}});
    put(doc,"scenarios",{{"id",1},{"name","空间过绳"},{"analysisType","Dynamic"},
        {"gravity",point(zero)},{"stepSize",1.e-5},{"endTime",.0001}});
    const auto r=solve(doc);
    const auto vector=[&](const QString& name){
        const auto& c=channel(r,"pulleyCables",1,name);
        require(c.size()==3*r.frames.size(),name+" 维数不符");
        return V(c[0],c[1],c[2]);
    };
    const auto value=[&](const QString& name){return channel(r,"pulleyCables",1,name).at(0);};
    const V fi=vector("AnchorForceI"),fj=vector("AnchorForceJ");
    V sum=fi+fj, moment=Vcross(example.i,fi)+Vcross(example.j,fj);
    double power=fi.Dot(example.vi)+fj.Dot(example.vj),loss=0.;
    for(int k=0;k<2;++k) {
        const auto index=QString::number(k+1);
        const auto f=vector("PulleyReaction_"+index),m=vector("PulleyMoment_"+index);
        sum+=f;
        moment+=Vcross(example.c[k],f)+m;
        power+=f.Dot(example.velocity[k])+m.Dot(example.omega[k]);
        loss+=value("PulleyLoss_"+index);
    }
    const QString label=friction?"空间摩擦轮 ":"空间等张力 ";
    const double speed=example.differential();
    const double residual=(power+40.*speed)*.001+loss+value("CableDampingLoss");
    test(label+"合力合矩",sum.Length()<1.e-8 && moment.Length()<1.e-7,QString("合力 %1 N，合矩 %2 N·mm").arg(sum.Length()).arg(moment.Length()));
    test(label+"绳长及偏角",std::abs(value("CableLengthRate")-speed)<1.e-6 &&
         std::abs(value("PulleyEntry_1")-std::atan2(13.,100.)*180./pi)<1.e-7 &&
         std::abs(value("PulleyExit_2")+std::atan2(10.,75.)*180./pi)<1.e-7,
         QString("入绳 %1° 出绳 %2°").arg(value("PulleyEntry_1")).arg(value("PulleyExit_2")));
    test(label+"功率平衡",std::abs(residual)<1.e-7 && std::abs(value("CableElasticEnergy")-.08)<1.e-9 &&
         std::abs(value("CableDampingLoss")-.00002*speed*speed)<1.e-7 && (friction ? loss>0. : std::abs(loss)<1.e-8),
         QString("摩擦耗散 %1 W，功率残差 %2 W").arg(loss).arg(residual));
}
} // namespace spatial_pulley

inline void checkSpatialPulleys() {
    spatial_pulley::checks();
    spatial_pulley::validateGeometry();
    spatial_pulley::virtualWork(false);
    spatial_pulley::virtualWork(true);
}
