#pragma once
#include "../check_models.h"
#include "NativeCableContact.h"
#include "NativePhysicalInput.h"
#include "motion/fea/NodeFEAxyzrot.h"

inline void checkCableContactTangents() {
    using V=motion::MotionVector<>;
    using State=motion::MotionState;
    using Delta=motion::MotionStateDelta;
    using Matrix=motion::MotionMatrixDynamic<>;
    auto body=std::make_shared<motion::MotionBody>();
    auto node=std::make_shared<motion::fea::MotionNodeFEAxyzrot>();
    std::vector<std::shared_ptr<motion::MotionLoadable>> vars{body,node};
    NativeTriangleMesh patch;
    patch.nodes={-10.,-10.,0., 10.,-10.,0.,10.,10.,0.,-10.,10.,0.};
    patch.triangles={0,1,2,0,2,3};
    auto surface=std::make_shared<NativeCableSurface>(patch);
    NativeCableNodeLoad load(vars,{2.,10000.,1.5,.10,.17,1.},{body,surface});
    motion::MotionQuaternion<> q;
    q.Q_from_AngAxis(.67,V(2.,-3.,7.).GetNormalized());
    const V offset(18.,-20.,4.),omega(.02,-.1,.3),v(3.,-4.,8.);
    const V pts[]={{-.4,2.,1.96},{11.,1.,1.65},{11.,11.,1.38},{3.,-2.,1.93},{3.,-2.,2.001}};
    const QString names[]={"面内","外棱","角点","共动","脱离"};
    const int nw=load.LoadGet_ndof_w();
    const int nx=load.LoadGet_ndof_x();
    require(nw==12 && nx==14,"切线验证的自由度数无效");
    for (int j=0;j<5;++j) {
        State x(nx,nullptr);
        Delta w(nw,nullptr);
        x.setConstant(0.);w.setConstant(0.);
        const auto P=offset+q.Rotate(pts[j]);
        const V slip=j==3?V(0.,0.,0.):V(.2,-.07,-.93);
        const auto U=v+q.Rotate(Vcross(omega,pts[j])+slip);
        x.segment(0,3)=offset.eigen();
        x(3)=q.e0();x(4)=q.e1();x(5)=q.e2();x(6)=q.e3();
        x.segment(7,3)=P.eigen();x(10)=1.;
        w.segment(0,3)=v.eigen();w.segment(3,3)=omega.eigen();
        w.segment(6,3)=U.eigen();
        Matrix k(nw,nw),r(nw,nw),m(nw,nw);
        load.ComputeJacobian(&x,&w,k,r,m);
        auto eval=[&](State& a,Delta& b){load.ComputeQ(&a,&b);return load.GetQ();};
        const auto base=eval(x,w);
        const V force(base(6),base(7),base(8)),reaction(base(0),base(1),base(2)),local(base(3),base(4),base(5));
        const V torque=q.Rotate(local)+Vcross(P-offset,force);
        const double power=force.Dot(U)+reaction.Dot(v)+local.Dot(omega);
        test("接触合力、合矩与功率 "+names[j],(force+reaction).Length()<1.e-8 &&
            torque.Length()<1.e-7 && (j==4?force.Length()==0.:force.Length()>0.) &&
            (j==3?std::abs(power)<1.e-8:std::abs(power-force.Dot(q.Rotate(slip)))<1.e-8),
            QString("合矩 %1 mN·mm，相对功率 %2 W").arg(torque.Length()).arg(power*1.e-6));
        Matrix k0(nw,nw),r0(nw,nw);
        for (int col=0;col<nw;++col) {
            const double h=1.e-7;
            Delta d(nw,nullptr),vp=w,vm=w;
            State xp(nx,nullptr),xm(nx,nullptr);
            d.setConstant(0.); d(col)=h;load.LoadStateIncrement(x,d,xp);
            d(col)=-h;load.LoadStateIncrement(x,d,xm);
            vp(col)+=h;vm(col)-=h;
            k0.col(col)=(eval(xm,w)-eval(xp,w))/(2.*h);
            r0.col(col)=(eval(x,vm)-eval(x,vp))/(2.*h);
        }
        const double ek=(k-k0).norm()/std::max(1.,k0.norm());
        const double er=(r-r0).norm()/std::max(1.,r0.norm());
        test("接触位置、速度切线 "+names[j], ek<1.e-6 && er<1.e-6 && m.isZero(),
            QString("相对误差 K %1，R %2").arg(ek).arg(er));
    }
}

inline void checkCableUnits() {
    const auto check=[](const QString& text,const QString& unit,double expected) {
        QString why;
        double value=0.;
        const bool ok=parsePhysicalValue(text,unit,value,why);
        test("线缆量纲 "+text,ok && std::abs(value-expected)<1.e-9*std::max(1.,std::abs(expected)),
            ok?QString("%1 %2").arg(value).arg(unit):why);
    };
    check("0.12 N·m²","N·mm²",120000.);
    check("1.5 g/cm³","kg/m³",1500.);
    check("45 g/m","kg/m",.045);
    check("1.3 m/s","mm/s",1300.);
    check("1000 N·s/m","N·s/mm",1.);
    check("0.03 cm²","mm²",3.);
    check("1.2 GPa","MPa",1200.);
    check("2[s^-1]","1/s",2.);
    check("3 ms⁻¹","1/s",3000.);
    check("1.5 g·cm⁻³","kg/m³",1500.);
    check("2[kg*m^-3]","kg/m³",2.);
    check("1 cm⁴","mm^4",10000.);
    QString why;double value=0.;
    for (const QString& input:QStringList{"120 N·mm","1[N·mm^]","2[N·mm^-]","1[N·mm^--2]","1[N·mm^7]"}) {
        const bool valid=parsePhysicalValue(input,"N·mm²",value,why);
        test("拒绝无效抗弯刚度 "+input,!valid && !why.isEmpty(),why);
    }
}
