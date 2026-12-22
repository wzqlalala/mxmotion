#pragma once
#include "motion/fea/CableContactSurface.h"
#include "motion/fea/CableOutput.h"

#include "motion/physics/Body.h"
#include "motion/physics/ImpactNormalLaw.h"
#include "motion/physics/LoadContainer.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>

namespace motion {
namespace fea {

struct CableContactParameters {
    double radiusMm=0.;
    double stiffness_mN_mm=0.;       // mN/mm
    double damping_mNs_mm=0.;       // mN·s/mm
    double rampMm=.1;
    double mu=0.;
    double transitionMmS=1.;
    // 0 保留自由节点球。正值按安装弦积分，刚度和阻尼改按单位初始长度输入（mN/mm²、mN·s/mm²）。
    double maxSpacingMm=0.;

    static constexpr int maxSamples=65536; // 每条线所有接触面合计，限制单次试探的几何查询次数。
    int intervals(double chordMm) const {
        if (!(maxSpacingMm>0.) || !std::isfinite(maxSpacingMm) ||
            !(chordMm>0.) || !std::isfinite(chordMm))
            throw std::invalid_argument("分布接触的最大间距和安装弦长必须为有限正数。");
        const double n=std::ceil(chordMm/maxSpacingMm);
        if (!(n<=maxSamples))
            throw std::invalid_argument("分布接触采样过密，请增大最大间距。");
        return std::max(1,static_cast<int>(n));
    }
};

struct CableContactTarget {
    std::shared_ptr<motion::MotionBody> body;
    std::shared_ptr<const CableContactSurface> surface;
};

// 每个自由节点或整条双节点弦与一个支承表面形成载荷块，试探时从当前状态重新查询。
// 节点只传递合力，不传递截面自旋力矩。刚体反力和节点力在同一点作用，保持合矩和功率一致。
class CableNodeLoad final : public motion::MotionLoadCustomMultiple {
    using V=motion::MotionVector<>;
    using Rot=motion::MotionQuaternion<>;
    using State=motion::MotionState;
    using Delta=motion::MotionStateDelta;
    using Mat=motion::MotionMatrixRef;
    using Hit=CableContactSurface::Point;

    CableContactParameters par;
    CableContactTarget target;
    int off;          // 动支承占前六个速度自由度
    int secondX=0, secondW=0; // 相对首节点的状态偏移。共旋节点含四元数，ANCF 节点含斜率
    int intervals=1;
    double left=1.,right=0.;
    std::vector<Hit> candidates, found;
    struct LocalState {
        Rot rot;
        V x;        // 支承质心系中的球心位置
        V u;        // 两平动速度之差在支承系中的分量
        V omega;    // 支承局部角速度
        V v;        // 支承系内的相对速度
    } state;
    struct Contribution {
        V surfaceForce, vt, direction;
        double normalMN, vn, speed, a, b, ramp, dramp;
    };

    template<class Emit>
    void visit(const State& x,const Delta& w,Emit onContact) {
        const auto& body=target.body;
        const V center=off?V(x(0),x(1),x(2)):body->GetPos();
        const V velocity=off?V(w(0),w(1),w(2)):body->GetPos_dt();
        state.rot=off?Rot(x(3),x(4),x(5),x(6)):body->GetRot();
        state.rot.Normalize();
        state.omega=off?V(w(3),w(4),w(5)):body->GetWvel_loc();
        const int px=off?7:0;
        const V p(x(px),x(px+1),x(px+2)),v(w(off),w(off+1),w(off+2));
        const V x0=state.rot.RotateBack(p-center),u0=state.rot.RotateBack(v-velocity);
        V chord(0.,0.,0.),speed(0.,0.,0.);
        if (secondX) {
            const int ix=px+secondX,iw=off+secondW;
            chord=state.rot.RotateBack(V(x(ix),x(ix+1),x(ix+2))-p);
            speed=state.rot.RotateBack(V(w(iw),w(iw+1),w(iw+2))-v);
        }
        for (int i=0;i<intervals;++i) {
            right=secondX?(i+.5)/intervals:0.;
            left=1.-right;
            state.x=x0+right*chord;
            state.u=u0+right*speed;
            state.v=state.u-Vcross(state.omega,state.x);
            target.surface->contacts(state.x,par.radiusMm,candidates,found);
            if (!found.empty()) onContact();
        }
    }

    Contribution evaluate(const Hit& hit) const {
        Contribution t{};
        t.vn=state.v.Dot(hit.normal);
        t.normalMN=motion::EvaluateImpactNormalForce(par.stiffness_mN_mm,par.damping_mNs_mm,1.,par.rampMm,hit.depth,t.vn);
        t.vt=state.v-t.vn*hit.normal;
        t.speed=t.vt.Length();
        const double reduced=t.speed/par.transitionMmS;
        const double f=std::tanh(reduced);
        // 低速区连续过渡，零速处取极限。a 为横向斜率，b 为沿滑动方向的斜率。
        t.a=(reduced>1.e-8)?f/t.speed:1./par.transitionMmS;
        t.b=(1.-f*f)/par.transitionMmS;
        t.direction=t.speed>1.e-12?t.vt/t.speed:V(0.,0.,0.);
        t.surfaceForce=t.normalMN*(hit.normal-par.mu*t.a*t.vt);
        const double h=std::max(0.,std::min(1.,hit.depth/par.rampMm));
        t.ramp=h*h*(3.-2.*h);
        t.dramp=6.*h*(1.-h)/par.rampMm;
        return t;
    }

    V increment(const Hit& hit,const Contribution& t,const V& dp,const V& dv) const {
        if (t.normalMN<=0.) return V(0.,0.,0.);
        const auto n=hit.normal;
        const auto dn=target.surface->normalIncrement(hit,state.x,dp);
        const double dh=-n.Dot(dp);
        const double dvn=dv.Dot(n)+state.v.Dot(dn);
        const double dfn=(par.stiffness_mN_mm-par.damping_mNs_mm*t.dramp*t.vn)*dh-par.damping_mNs_mm*t.ramp*dvn;
        const auto dvt=dv-dvn*n-t.vn*dn;
        const auto dslip=t.a*dvt+(t.b-t.a)*t.direction*t.direction.Dot(dvt);
        return dfn*(n-par.mu*t.a*t.vt)+t.normalMN*(dn-par.mu*dslip);
    }

public:
    CableNodeLoad(std::vector<std::shared_ptr<motion::MotionLoadable>>& items,
                  const CableContactParameters& params,const CableContactTarget& support,double chordMm=0.)
        :motion::MotionLoadCustomMultiple(items),par(params),target(support),
         off(support.body && !support.body->GetBodyFixed()?6:0) {
        if (!support.body || !support.surface)
            throw std::invalid_argument("线缆接触面无效。");
        const bool distributed=par.maxSpacingMm!=0.;
        const size_t first=off?1:0;
        if (items.size()!=first+(distributed?2:1))
            throw std::invalid_argument("请按接触方式提供一个自由节点或一对相邻节点。");
        if (distributed) {
            secondX=items[first]->LoadableGet_ndof_x();
            secondW=items[first]->LoadableGet_ndof_w();
            intervals=par.intervals(chordMm);
            // 固定材料求积权重随安装弦确定，拉伸后不随当前长度改变，也没有长度导数项。
            const double weight=chordMm/intervals;
            par.stiffness_mN_mm*=weight;
            par.damping_mNs_mm*=weight;
            if (!std::isfinite(par.stiffness_mN_mm) || !std::isfinite(par.damping_mNs_mm))
                throw std::invalid_argument("分布接触系数与弦长乘积超出范围。");
        }
    }
    motion::MotionObj* Clone() const override {return new CableNodeLoad(*this);}
    bool IsStiff() override {return true;}
    void LoadIntLoadResidual_Mv(motion::MotionVectorDynamic<>&,const motion::MotionVectorDynamic<>&,double) override {}

    void ComputeQ(State* x,Delta* w) override {
        load_Q.setZero();
        visit(*x,*w,[&] {
            V local(0.,0.,0.);
            for (const auto& hit:found) local+=evaluate(hit).surfaceForce;
            const auto force=state.rot.Rotate(local);
            load_Q.segment(off,3)+=left*force.eigen();
            if (secondW) load_Q.segment(off+secondW,3)+=right*force.eigen();
            if (off) {
                load_Q.head(3)-=force.eigen();
                load_Q.segment(3,3)-=Vcross(state.x,local).eigen();
            }
        });
    }

    void ComputeJacobian(State* x,Delta* w,Mat k,Mat r,Mat m) override {
        k.setZero(); r.setZero(); m.setZero();
        visit(*x,*w,[&] { addJacobian(k,r); });
    }

private:
    void addJacobian(Mat k,Mat r) const {
        // 刚体速度块为全局平动、局部转动。节点的斜率或转动自由度不直接承受接触载荷。
        const V zero(0.,0.,0.);
        for (int col=0;col<off+3;++col) {
            V unit(0.,0.,0.);
            unit[col%3]=1.;
            const bool rotation=off && col>=3 && col<6;
            const V theta=rotation?unit:zero;
            const V translation=rotation?zero:state.rot.RotateBack(col<off?-unit:unit);
            const V dx=translation-Vcross(theta,state.x);
            const V dv=-Vcross(theta,state.u)-Vcross(state.omega,dx);
            V df(0.,0.,0.), dr(0.,0.,0.), f(0.,0.,0.);
            for (const auto& hit:found) {
                const auto t=evaluate(hit);
                f+=t.surfaceForce;
                df+=increment(hit,t,dx,dv);
                dr+=increment(hit,t,zero,dx);
            }
            const V worldK=state.rot.Rotate(df+Vcross(theta,f));
            const V worldR=state.rot.Rotate(dr);
            // 对同一虚拟接触点先求单点切线，再将点行和点列同时用线性形函数映回两端。
            const auto scatter=[&](int c,double scale) {
                k.block(off,c,3,1)-=left*scale*worldK.eigen();
                r.block(off,c,3,1)-=left*scale*worldR.eigen();
                if (secondW) {
                    k.block(off+secondW,c,3,1)-=right*scale*worldK.eigen();
                    r.block(off+secondW,c,3,1)-=right*scale*worldR.eigen();
                }
                if (off) {
                    k.block(0,c,3,1)+=scale*worldK.eigen();
                    r.block(0,c,3,1)+=scale*worldR.eigen();
                    k.block(3,c,3,1)+=scale*(Vcross(dx,f)+Vcross(state.x,df)).eigen();
                    r.block(3,c,3,1)+=scale*Vcross(state.x,dr).eigen();
                }
            };
            if (secondW && col>=off) {
                scatter(col,left);
                scatter(col+secondW,right);
            } else scatter(col,1.);
        }
    }

public:
    void sample(CableContactReading& values) {
        State x(LoadGet_ndof_x(),nullptr);
        Delta w(LoadGet_ndof_w(),nullptr);
        LoadGetStateBlock_x(x); LoadGetStateBlock_w(w);
        visit(x,w,[&] { accumulate(values); });
    }
private:
    void accumulate(CableContactReading& values) const {
        for (const auto& hit:found) {
            const auto t=evaluate(hit);
            const V force=state.rot.Rotate(t.surfaceForce);
            for (int i=0;i<3;++i) values.resultantN[i]+=.001*force[i];
            const double tangent=par.mu*t.normalMN*t.a*t.speed;
            values.normalN+=.001*t.normalMN;
            values.tangentialN+=.001*tangent;
            values.depthMm=std::max(values.depthMm,hit.depth);
            values.totalDepthMm+=hit.depth;
            values.lossW+=1.e-6*std::max(0.,(par.stiffness_mN_mm*hit.depth-t.normalMN)*t.vn+tangent*t.speed);
            ++values.count;
        }
    }
};

struct CableContactSet {
    CableContactParameters params;
    std::vector<CableContactTarget> targets;
    std::vector<std::shared_ptr<motion::MotionLoadable>> nodes;
    std::vector<std::shared_ptr<CableNodeLoad>> loads;

    void validateSampling(const std::vector<MotionVector<>>& installation) const {
        if (params.maxSpacingMm==0.) return;
        if (installation.size()<2 || targets.empty())
            throw std::invalid_argument("分布接触需要安装弦段和接触表面。");
        size_t remaining=CableContactParameters::maxSamples/targets.size();
        for (size_t i=1;i<installation.size();++i) {
            const auto n=params.intervals((installation[i]-installation[i-1]).Length());
            if (static_cast<size_t>(n)>remaining)
                throw std::invalid_argument("分布接触采样与目标组合超过 65536，请增大间距或减少接触表面。");
            remaining-=n;
        }
    }
    void attach(motion::MotionLoadContainer& container,const std::vector<MotionVector<>>& installation={}) {
        const bool distributed=params.maxSpacingMm!=0.;
        if (distributed) {
            if (nodes.size()!=installation.size())
                throw std::invalid_argument("分布接触的安装节点数与线缆不符。");
            validateSampling(installation);
        }
        const size_t count=distributed?nodes.size()-1:nodes.size();
        for (size_t i=0;i<count;++i) {
            const double chord=distributed?(installation[i+1]-installation[i]).Length():0.;
            for (const auto& target:targets) {
                std::vector<std::shared_ptr<motion::MotionLoadable>> items;
                if (!target.body->GetBodyFixed()) items.push_back(target.body);
                items.push_back(nodes[i]);
                if (distributed) items.push_back(nodes[i+1]);
                auto load=std::make_shared<CableNodeLoad>(items,params,target,chord);
                loads.push_back(load);
                container.Add(load);
            }
        }
    }
    CableContactReading sample() const {
        CableContactReading values;
        for (const auto& load:loads) load->sample(values);
        return values;
    }
};
} // namespace fea
} // namespace motion
