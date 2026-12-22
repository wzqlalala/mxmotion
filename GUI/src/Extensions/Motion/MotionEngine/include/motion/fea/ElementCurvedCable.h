#pragma once

#include "motion/fea/ElementCableANCF.h"
#include "motion/fea/NodeFEAxyzD.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace motion {
namespace fea {

// 预弯索不带截面转角。采用等向抗弯、参考 Green 应变和参考曲率模的能量，
// 保留原单元的自由度、质量和重力。不能用来判断带材正反面、扭矩或有向反弯。
class MotionElementCurvedCable final : public motion::fea::MotionElementCableANCF
{
    using V = motion::MotionVector<>;
    using Coords = std::array<V,4>;
    using Weights = std::array<double,4>;
    using Force = motion::MotionVectorDynamic<>;
    struct Section {
        Weights d;
        Weights dd;
        double curvature20;
    };
    struct State {
        V t;
        V u;
        double tt;
        double k2;
    };
    struct Sample {
        Section section;
        double weight;
    };

    Coords ref_;
    double length_, ea_, ei_;
    std::array<Sample,5> axial_;
    std::array<Sample,3> bending_;

    // 首端为局部原点。避免模型远离世界原点时两个大数经形函数放大后相减。
    Coords current() {
        return {V(0,0,0), GetNodeA()->GetD(), GetNodeB()->GetPos()-GetNodeA()->GetPos(), GetNodeB()->GetD()};
    }

    static State state(const Coords& q, const Section& shape) {
        auto derivative = [&](const Weights& w) {
            return q[1]*w[1]+q[2]*w[2]+q[3]*w[3];
        };
        const auto t = derivative(shape.d);
        const auto u = derivative(shape.dd);
        const double tt = std::max(1e-20, t.Length2());
        return {t,u,tt,Vcross(t,u).Length2()/(tt*tt*tt)};
    }

    Section shape(double x) const {
        const double a = 6.0*x*(x-1.0)/length_;
        const double b = (12.0*x-6.0)/(length_*length_);
        Section s{{a,1.0-4.0*x+3.0*x*x,-a,x*(3.0*x-2.0)},
                  {b,(6.0*x-4.0)/length_,-b,(6.0*x-2.0)/length_},0.};
        const auto initial = state(ref_,s);
        s.curvature20 = initial.k2*length_*length_ < 1e-24 ? 0.0 : initial.k2;
        return s;
    }

    // 近无应变时两个切向模方非常接近。先在节点层取增量，再用
    // (t - t0)·(t + t0) 计算应变，避免大轴向刚度放大相消误差。
    double tangentSquareChange(const Coords& q,const Section& s,const State& p) const {
        const auto dt=(q[1]-ref_[1])*s.d[1]+(q[2]-ref_[2])*s.d[2]+(q[3]-ref_[3])*s.d[3];
        return dt.Dot(p.t*2.-dt);
    }

    // 预弯段接近拉直时，曲率模在零点无方向，使用随参考曲率缩放的平滑范数。
    static double smooth2(const Section& s) { return 1e-12*s.curvature20; }

    // 对三个标量不变量 t²、t·u、u² 求导。组装解析内力和一致切线刚度。
    template<class Add>
    void evaluate(const Coords& q, Force* f, Add add, bool tangent) const {
        for (const auto& point : axial_) {
            const auto& s = point.section;
            const auto p = state(q,s);
            const double k = point.weight*ea_;
            const double eps = 0.5*tangentSquareChange(q,s,p);
            for (int i=0; i<12; ++i) {
                const double di = s.d[i/3];
                const double ti = p.t[i%3];
                if (f) (*f)(i) -= k*eps*di*ti;
                if (tangent) {
                    for (int j=0; j<=i; ++j)
                        add(i,j,k*di*s.d[j/3]*(ti*p.t[j%3]+(i%3==j%3 ? eps : 0.0)));
                }
            }
        }
        for (const auto& point : bending_) {
            const auto& s = point.section;
            const auto p = state(q,s);
            const double c = p.t.Dot(p.u);
            const double h = p.u.Length2();
            const double inv = 1.0/p.tt;
            const double inv2 = inv*inv, inv3 = inv2*inv, inv4 = inv3*inv;
            // g = 曲率平方 = h/tt² - c²/tt³。
            const double gs = -2.0*h*inv3 + 3.0*c*c*inv4;
            const double gc = -2.0*c*inv3;
            const double gh = inv2;
            const double gss = 6.0*h*inv4 - 12.0*c*c*inv4*inv;
            const double gsc = 6.0*c*inv4;
            const double gsh = -2.0*inv3;
            const double gcc = -2.0*inv3;
            const double k2 = p.k2 + smooth2(s);
            const double ratio = s.curvature20 > 0.0 ? std::sqrt((s.curvature20+smooth2(s))/k2) : 0.0;
            const double w = ei_*point.weight;
            const double dEdg = 0.5*w*(1.0-ratio);
            const double d2Edg2 = ratio>0.0 ? (0.25*w*ratio)/k2 : 0.0;
            double ds[12], dc[12], dh[12], dg[12];
            for (int i=0; i<12; ++i) {
                const double di = s.d[i/3], bi = s.dd[i/3];
                const double ti = p.t[i%3], ui = p.u[i%3];
                ds[i] = 2.0*di*ti;
                dc[i] = di*ui+bi*ti;
                dh[i] = 2.0*bi*ui;
                dg[i] = gs*ds[i]+gc*dc[i]+gh*dh[i];
                if (f) (*f)(i) -= dEdg*dg[i];
                if (!tangent) continue;
                for (int j=0; j<=i; ++j) {
                    double d2g = gss*ds[i]*ds[j]+gsc*(ds[i]*dc[j]+dc[i]*ds[j])
                               + gsh*(ds[i]*dh[j]+dh[i]*ds[j])+gcc*dc[i]*dc[j];
                    if (i%3==j%3) {
                        const double dj=s.d[j/3], bj=s.dd[j/3];
                        d2g += 2.0*gs*di*dj + gc*(di*bj+bi*dj) + 2.0*gh*bi*bj;
                    }
                    add(i,j,dEdg*d2g+d2Edg2*dg[i]*dg[j]);
                }
            }
        }
    }

    using Rates = std::array<double,12>;
    double alpha_, beta_;
    bool massReady_ = false;

    Rates velocities() {
        const Coords v{GetNodeA()->GetPos_dt(),GetNodeA()->GetD_dt(),GetNodeB()->GetPos_dt(),GetNodeB()->GetD_dt()};
        Rates out{};
        for (int i=0;i<12;++i) out[i]=v[i/3][i%3];
        return out;
    }

    // β 乘材料刚度，只阻尼应变率。去除几何刚度项，避免受压时出现负耗散。
    template<class Add>
    void damping(const Coords& q, Add add) const {
        for (const auto& sample : axial_) {
            const auto& s=sample.section;
            const auto p=state(q,s);
            const double scale=beta_*ea_*sample.weight;
            for (int i=0;i<12;++i) {
                const double a=scale*s.d[i/3]*p.t[i%3];
                for (int j=0;j<=i;++j) add(i,j,a*s.d[j/3]*p.t[j%3]);
            }
        }
        for (const auto& sample : bending_) {
            const auto& s=sample.section;
            const auto p=state(q,s);
            const double scale=beta_*ei_*sample.weight;
            const double inv=1./p.tt;
            const double c=p.t.Dot(p.u)*inv;
            const double k=std::sqrt(p.k2);
            if (p.k2*length_*length_ <= 1e-20) {
                // 直线处没有唯一弯曲方向，对两个法向的曲率率同时作用。
                for (int i=0;i<12;++i) {
                    const double a=scale*inv*inv*(s.dd[i/3]-c*s.d[i/3]);
                    for (int j=0;j<=i;++j) {
                        const double normal=(i%3==j%3 ? 1. : 0.)-p.t[i%3]*p.t[j%3]*inv;
                        add(i,j,a*(s.dd[j/3]-c*s.d[j/3])*normal);
                    }
                }
            } else {
                const V unit=(p.u-p.t*c)*(inv/k);
                Rates gradient{};
                for (int i=0;i<12;++i) {
                    gradient[i]=((s.dd[i/3]-c*s.d[i/3])*unit[i%3]-2.*k*s.d[i/3]*p.t[i%3])*inv;
                    for (int j=0;j<=i;++j) add(i,j,scale*gradient[i]*gradient[j]);
                }
            }
        }
    }

    // 材料阻尼为 C(q) v。隐式迭代除速度导数 C 外，还需要位形导数 d(Cv)/dq；
    // 后者通常不对称，不能按弹性切线只装配半个矩阵。
    template<class Add>
    void dampingPosition(const Coords& q,const Rates& rates, Add add) const {
        const auto velocity=[&](int a){return V(rates[3*a],rates[3*a+1],rates[3*a+2]);};
        for (const auto& sample:axial_) {
            const auto& s=sample.section;
            const auto t=state(q,s).t;
            V td(0.,0.,0.);
            for (int a=0;a<4;++a) td+=s.d[a]*velocity(a);
            const auto relative=t.Dot(td);
            const double scale=beta_*ea_*sample.weight;
            for (int i=0;i<12;++i)
                for (int j=0;j<12;++j)
                    add(i,j,scale*s.d[i/3]*s.d[j/3]*(t[i%3]*td[j%3]+(i%3==j%3?relative:0.)));
        }
        for (const auto& sample:bending_) {
            const auto& s=sample.section;
            const auto p=state(q,s);
            const double inv=1./p.tt, c=p.t.Dot(p.u)*inv;
            const double scale=beta_*ei_*sample.weight;
            const double k=std::sqrt(p.k2);
            const bool straight=p.k2*length_*length_<=1.e-20;
            const V n=straight ? V(0.,0.,0.) : (p.u-c*p.t)*(inv/k);
            const auto normal=[&](const V& a){return a-inv*p.t.Dot(a)*p.t;};
            Rates g{};
            double rate=0.;
            V w(0.,0.,0.);
            for (int a=0;a<4;++a) {
                const double h=inv*(s.dd[a]-c*s.d[a]);
                if (straight) {
                    w+=h*velocity(a);
                } else {
                    const V ga=h*n-(2.*k*s.d[a]*inv)*p.t;
                    rate+=ga.Dot(velocity(a));
                    for (int b=0;b<3;++b) g[3*a+b]=ga[b];
                }
            }
            for (int j=0;j<12;++j) {
                V axis(0.,0.,0.);axis[j%3]=1.;
                const auto dt=s.d[j/3]*axis, du=s.dd[j/3]*axis;
                const double dlog=-2.*inv*dt.Dot(p.t);
                const double dc=inv*(dt.Dot(p.u)+p.t.Dot(du))+c*dlog;
                if (straight) {
                    V dw(0.,0.,0.);
                    for (int a=0;a<4;++a)
                        dw+=inv*((s.dd[a]-c*s.d[a])*dlog-dc*s.d[a])*velocity(a);
                    const auto proj=normal(w);
                    const auto dproj=normal(dw)-inv*(p.t.Dot(w)*(dt+dlog*p.t)+dt.Dot(w)*p.t);
                    for (int a=0;a<4;++a) {
                        const double h=inv*(s.dd[a]-c*s.d[a]);
                        const auto grad=(h*dlog-inv*dc*s.d[a])*proj+h*dproj;
                        for (int b=0;b<3;++b) add(3*a+b,j,scale*grad[b]);
                    }
                } else {
                    const auto dn=(inv/k)*(du-dc*p.t-c*dt)+(dlog-g[j]/k)*n;
                    Rates dg{};
                    double dv=0.;
                    for (int a=0;a<4;++a) {
                        const auto h=s.dd[a]-c*s.d[a];
                        const auto dga=inv*((h*dlog-s.d[a]*dc)*n+h*dn
                            -2.*s.d[a]*((g[j]+k*dlog)*p.t+k*dt));
                        dv+=dga.Dot(velocity(a));
                        for (int b=0;b<3;++b) dg[3*a+b]=dga[b];
                    }
                    for (int i=0;i<12;++i) add(i,j,scale*(dg[i]*rate+g[i]*dv));
                }
            }
        }
    }

public:
    MotionElementCurvedCable(const V& delta, const V& a, const V& b, double ea, double ei,
                      double alpha=0., double beta=0.)
        : ref_{V(0,0,0),a,delta,b}, length_(delta.Length()), ea_(ea), ei_(ei),
          alpha_(alpha), beta_(beta) {
        // 轴向五点、弯曲三点高斯积分，与直线参考索的积分阶次一致。
        const double x[] = {-0.906179845938664,-0.538469310105683,0.,0.538469310105683,0.906179845938664};
        const double w[] = {0.236926885056189,0.478628670499366,0.568888888888889,0.478628670499366,0.236926885056189};
        for (int i=0; i<5; ++i) axial_[i]={shape((1.0+x[i])*0.5),w[i]*length_*0.5};
        for (int i=0; i<3; ++i)
            bending_[i]={shape(0.5+0.5*(i-1)*std::sqrt(0.6)),length_*(i==1 ? 8.0 : 5.0)/18.0};
    }

    void ComputeMassMatrix() override {
        motion::fea::MotionElementCableANCF::ComputeMassMatrix();
        massReady_=true;
    }

    void ComputeInternalForces(Force& f) override {
        f.setZero(12);
        const auto q=current();
        evaluate(q,&f,[](int,int,double){},false);
        if (beta_==0. && alpha_==0.) return;
        const auto v=velocities();
        if (alpha_>0. && massReady_) {
            motion::MotionMatrixDynamic<> massMatrix(12,12);
            ComputeMmatrixGlobal(massMatrix);
            for (int i=0;i<12;++i)
                for (int j=0;j<12;++j)
                    f(i)-=alpha_*massMatrix(i,j)*v[j];
        }
        if (beta_>0.) damping(q,[&](int i,int j,double a){
            f(i)-=a*v[j];
            if (i!=j) f(j)-=a*v[i];
        });
    }

    void ComputeKRMmatricesGlobal(motion::MotionMatrixRef H, double k, double r, double m) override {
        const auto scale=m+r*alpha_;
        if (scale!=0. && massReady_) {
            ComputeMmatrixGlobal(H);
            H *= scale;
        } else {
            H.setZero();
        }
        const auto q=current();
        if (k!=0.) evaluate(q,nullptr,[&](int i,int j,double a) {
            H(i,j) += k*a;
            if (i!=j) H(j,i) += k*a;
        },true);
        if (k!=0. && beta_>0.) dampingPosition(q,velocities(),[&](int i,int j,double a){
            H(i,j) += k*a;
        });
        if (r!=0. && beta_>0.) damping(q,[&](int i,int j,double a) {
            H(i,j) += r*a;
            if (i!=j) H(j,i) += r*a;
        });
    }

    // 轴力是轴向能量对局部伸长比的导数。直接把 EA 乘 Green 应变会漏掉当前伸长比。
    void elasticSection(double eta, double& axialN, double& bendingNmm) {
        const auto s = shape((eta+1.0)*0.5);
        const auto q = current();
        const auto p = state(q,s);
        axialN = .0005 * ea_ * tangentSquareChange(q,s,p) * std::sqrt(p.tt);
        const double k = std::sqrt(p.k2+smooth2(s)) - std::sqrt(s.curvature20+smooth2(s));
        bendingNmm = .001 * ei_ * std::abs(k);
    }

    void EvaluateSectionStrain(double eta, V& strain) override {
        const auto s = shape((eta+1.0)*0.5);
        const auto q = current();
        const auto p = state(q,s);
        strain = V(tangentSquareChange(q,s,p),std::sqrt(p.k2+smooth2(s))-std::sqrt(s.curvature20+smooth2(s)),0.0);
    }
};

} // namespace fea
} // namespace motion
