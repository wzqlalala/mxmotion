#pragma once
#include "cable_energy.h"

namespace cable_energy_test {
inline void damping(bool flat, double alpha, double beta) {
    using Vector=motion::MotionVectorDynamic<>;
    constexpr double ea=10000., ei=17000., massLength=.00005;
    const V delta(50.,flat?0.:4.,0.);
    const double l=delta.Length();
    const Shape ref{V(0.,0.,0.),delta.GetNormalized(),delta,V(1.,0.,0.)};
    MotionOcc::NativeCurvedCable elem(delta,ref[1],ref[3],ea,ei,alpha,beta);
    auto a=motion_types::make_shared<motion::fea::MotionNodeFEAxyzD>(ref[0],ref[1]);
    auto b=motion_types::make_shared<motion::fea::MotionNodeFEAxyzD>(ref[2],ref[3]);
    elem.SetNodes(a,b);
    auto sec=motion_types::make_shared<motion::fea::MotionBeamSectionCable>();
    sec->SetArea(5.);
    sec->SetDensity(massLength/5.);
    elem.SetSection(sec);
    elem.SetRestLength(l);
    elem.ComputeMassMatrix();

    auto solveRate=[&](const Vector& v) {
        const auto xyz=[&](int i){return V(v(i),v(i+1),v(i+2));};
        a->SetPos_dt(xyz(0));a->SetD_dt(xyz(3));b->SetPos_dt(xyz(6));b->SetD_dt(xyz(9));
        Vector f(12);
        elem.ComputeInternalForces(f);
        return f;
    };
    const auto tag=QString("%1 α=%2 β=%3 ").arg(flat?"直索":"预弯索").arg(alpha).arg(beta);
    Vector v(12);v.setZero(); v(1)=v(7)=30.;
    const double expected=alpha*massLength*l*900.;
    test(tag+"等速平移与一致质量", std::abs(-v.dot(solveRate(v))-expected)<1.e-8);
    const V spin(.05,.9,.8);
    for (int i=0;i<4;++i) {
        const auto w=Vcross(spin,ref[i]);
        for (int j=0;j<3;++j) v(3*i+j)=w[j];
    }
    if (alpha==0.)
        test(tag+"刚体转动无材料阻尼",solveRate(v).norm()<1.e-8);
    if (alpha==0. && flat) {
        v.setZero();v(3)=v(9)=.4; v(6)=.4*l;
        test(tag+"均匀拉伸功率",std::abs(-v.dot(solveRate(v))-beta*ea*l*.16)<1.e-7);
        v.setZero();v(7)=.5*.004*l*l; v(10)=.004*l;
        test(tag+"平面纯弯功率",std::abs(-v.dot(solveRate(v))-beta*ei*l*.004*.004)<1.e-9);
    }
    motion::MotionMatrixDynamic<> C(12,12);
    elem.ComputeKRMmatricesGlobal(C,0.,1.,0.);
    bool ok = (C-C.transpose()).norm()<1.e-9;
    if (alpha==0. && beta==0.) ok = ok && C.norm()==0.;
    for (int seed=1;seed<=127;++seed) {
        for (int k=0;k<12;++k) v(k)=std::sin((.17*k+.51)*seed);
        Vector f=solveRate(v);
        ok=ok && v.dot(f)<=1.e-9 && (C*v+f).norm()<1.e-8;
    }
    test(tag+"127 组速度下耗散非负及速度导数",ok);
    if (beta>0.) {
        Shape q=ref;
        q[1]+=V(.01,-.022,.013);q[2]+=V(.07,.014,-.23);q[3]+=V(.003,-.011,.087);
        const auto load=[&](const Shape& p) {
            a->SetPos(p[0]);a->SetD(p[1]);b->SetPos(p[2]);b->SetD(p[3]);
            Vector value(12);elem.ComputeInternalForces(value);return value;
        };
        load(q);
        motion::MotionMatrixDynamic<> k(12,12);
        elem.ComputeKRMmatricesGlobal(k,1.,0.,0.);
        double err=0.;
        for(int i=0;i<12;++i){
            const double h=(i/3)%2?1.e-7:4.e-6;
            Shape neg=q,pos=q;
            neg[i/3][i%3]-=h;pos[i/3][i%3]+=h;
            const auto low=load(neg),high=load(pos);
            const auto column=(low-high)/(2.*h);
            err=std::max(err,(column-k.col(i)).norm()/std::max(1.,column.norm()));
        }
        test(tag+"非零速度下位形导数",err<3.e-6,QString("相对误差 %1").arg(err));
    }
}
} // namespace cable_energy_test

inline void checkCableDamping() {
    for (bool straight : {false,true}) {
        cable_energy_test::damping(straight,0.,0.);
        cable_energy_test::damping(straight,1.4,0.);
        cable_energy_test::damping(straight,0.,.003);
        cable_energy_test::damping(straight,1.4,.003);
    }
}
