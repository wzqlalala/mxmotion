#pragma once
#include "../check_models.h"
#include "NativeCurvedCable.h"
#include <cmath>
#include <array>
#include <algorithm>

// 单元脱离求解器单独检查。能量从端点几何和 Hermite 导数重建，不调用单元的应变函数。
namespace cable_energy_test {
using V = motion::MotionVector<>;
using Shape = std::array<V,4>;

inline std::pair<double,double> sample(const Shape& q, double x, double l) {
    const auto secant = (q[2]-q[0])/l;
    const auto curvature = (secant*6.-q[1]*4.-q[3]*2.)/l;
    const auto rate = (q[1]+q[3]-secant*2.)*(6./l/l);
    const auto slope = q[1]+curvature*x+rate*(0.5*x*x);
    return {0.5*(slope.Length2()-1.0), Vcross(slope,curvature+rate*x).Length()/std::pow(slope.Length(),3)};
}

inline double energy(const Shape& ref, const Shape& q, double ea, double ei) {
    double total = 0.;
    const double l=(ref[2]-ref[0]).Length();
    const double root = std::sqrt(10./7.);
    const double x5[]={0.,std::sqrt(5.+2.*root)/3.,std::sqrt(5.-2.*root)/3.};
    const double w5[]={128./225.,(322.-13.*std::sqrt(70.))/900.,(322.+13.*std::sqrt(70.))/900.};
    for (int i=-2;i<=2;++i) {
        const double x = 0.5*l*(1.+(i<0?-1.:1.)*x5[std::abs(i)]);
        const double strain = sample(q,x,l).first - sample(ref,x,l).first;
        total+=0.25*l*w5[std::abs(i)]*ea*strain*strain;
    }
    for (int i=-1;i<=1;++i) {
        const double x = 0.5*l*(1.+i*std::sqrt(3./5.));
        const double dk = sample(q,x,l).second - sample(ref,x,l).second;
        total+=0.25*l*(i==0?8.:5.)/9.*ei*dk*dk;
    }
    return total;
}

inline Shape rotated(Shape q) {
    // 任意轴的正交旋转及平移，平移只作用于位置。
    auto rotation=[](const V& v) {
        const V a = V(1.,2.,-4.).GetNormalized();
        return v*std::cos(1.3)+Vcross(a,v)*std::sin(1.3)+a*(a.Dot(v)*(1.-std::cos(1.3)));
    };
    for (auto& v:q) v=rotation(v);
    q[0]+=V(7.,-421.,18.);
    q[2]+=V(7.,-421.,18.);
    return q;
}

inline void validate(bool flat) {
    const QString label=flat ? "直索装配" : "预弯装配";
    const double ea=10000.,ei=17000.;
    const V delta(50.,flat?0.:5.,0.);
    const Shape ref{V(0.,0.,0.),delta.GetNormalized(),delta,V(1.,0.,0.)};
    MotionOcc::NativeCurvedCable element(delta,ref[1],ref[3],ea,ei);
    auto left = motion_types::make_shared<motion::fea::MotionNodeFEAxyzD>(ref[0],ref[1]);
    auto right = motion_types::make_shared<motion::fea::MotionNodeFEAxyzD>(ref[2],ref[3]);
    element.SetNodes(left,right);
    auto load = [&](const Shape& state) {
        left->SetPos(state[0]); left->SetD(state[1]);
        right->SetPos(state[2]); right->SetD(state[3]);
        motion::MotionVectorDynamic<> out(12);
        element.ComputeInternalForces(out);
        return out;
    };
    const auto translated=rotated(ref);
    const auto initial=load(ref);
    const auto rotatedForce=load(translated);
    test(label+" 刚体变换不产生内力",initial.norm()<1e-8 && rotatedForce.norm()<1e-7,
         QString("初态 %1 刚转 %2").arg(initial.norm()).arg(rotatedForce.norm()));
    Shape q=ref;
    q[0] += V(.02,-.03,.007);
    q[1] += V(.001,.013,-.045);
    q[2] += V(.04,-.2,.144);
    q[3] += V(.003,.011,.02);
    const auto base=load(q);
    motion::MotionMatrixDynamic<> tangent(12,12);
    element.ComputeKRMmatricesGlobal(tangent,1.,0.,0.);
    double derivative=0.,jacobian=0.;
    for (int k=0; k<12; ++k) {
        const double h=(k/3)%2?1e-7:4e-6;
        Shape neg=q, pos=q;
        neg[k/3][k%3]-=h;pos[k/3][k%3]+=h;
        const double expected=-(energy(ref,pos,ea,ei)-energy(ref,neg,ea,ei))/(2.*h);
        derivative=std::max(derivative,std::abs(base(k)-expected)/std::max(1.,std::abs(expected)));
        const auto low=load(neg),high=load(pos);
        const auto column=(low-high)/(2.*h);
        jacobian=std::max(jacobian,(column-tangent.col(k)).norm()/std::max(1.,column.norm()));
    }
    test(label+" 能量导数与内力",derivative<2e-6,QString("相对误差上界 %1").arg(derivative));
    test(label+" 切线刚度对称及逐列差分",jacobian<1e-6 && (tangent-tangent.transpose()).norm()<1.e-7,
         QString("最大相对列差 %1").arg(jacobian));
    V force(0.,0.,0.), moment(0.,0.,0.);
    for (int k=0;k<4;++k) {
        const V fk(base(3*k),base(3*k+1),base(3*k+2));
        if (k%2==0) force += fk;
        moment += Vcross(q[k],fk);
    }
    const double e0=energy(ref,q,ea,ei),e1=energy(ref,rotated(q),ea,ei);
    test(label+" 内力与力矩平衡",force.Length()<1e-7 && moment.Length()<1e-7 && std::abs(e0-e1)<1e-8,
         QString("合力 %1 合矩 %2 能量差 %3").arg(force.Length()).arg(moment.Length()).arg(e1-e0));
}
} // namespace cable_energy_test

inline void checkCableEnergy() {
    cable_energy_test::validate(false);
    cable_energy_test::validate(true);
}
