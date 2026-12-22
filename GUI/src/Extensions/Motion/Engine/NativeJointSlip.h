#pragma once
#pragma execution_character_set("utf-8")

#include "motion/physics/Body.h"
#include "motion/physics/JointFrictionMeasurement.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/Marker.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>

namespace MotionOcc::JointSlip {

// 极低速时以连续滑移逼近干摩擦。角速度先按有效半径换成表面速度。
// 峰值速度和过零区宽度均按 mm/s 定义，不随转动角度单位变化。
struct Law {
    double muStatic=0., muKinetic=0., speed=1.;
    double arm=1.;              // 平动取 1，转动取摩擦半径 (mm)
    double damping=0.;          // mN·s/mm 或 mN·mm·s/rad

    struct Reading { double effort, resistance; }; // 动作体轴向力或力矩，负速度导数
    Reading evaluate(double rate,double normal) const {
        const double x=rate*arm/speed;
        const double dry=std::tanh(10.*x);
        const double rise=std::abs(x)<16. ? std::max(0.,muStatic-muKinetic)*std::exp(.5*(1.-x*x)) : 0.;
        const double coeff=muKinetic*dry+(rise>0.?x*rise:0.);
        const double slope=10.*muKinetic*(1.-dry*dry)+(rise>0.?rise*(1.-x*x):0.);
        const double scale=arm*normal;
        return {-scale*coeff-damping*rate,scale*(arm/speed)*slope+damping};
    }
};

// 按运动副原有的标记点施力，使两侧刚体和柔性体沿用同一载荷传递路径。
// 计算和输出共用 read，不从约束反力矩中扣减或重复加上黏性项。
class AxialForce final : public motion::MotionFunction {
    std::weak_ptr<motion::MotionLinkLock> owner;
    Law law;
    bool angular;
public:
    AxialForce(const std::shared_ptr<motion::MotionLinkLock>& joint,Law p,bool rotation)
        :owner(joint),law(p),angular(rotation) {}
    AxialForce* Clone() const override {return new AxialForce(*this);}
    Law::Reading read() const {
        auto joint=owner.lock();
        if (!joint || joint->IsDisabled() || joint->IsBroken() || !joint->GetFriction().enabled) return {};
        const double v=angular?joint->GetRelWvel().z():joint->GetRelM_dt().pos.z();
        return law.evaluate(v,joint->GetFriction().cached_normal_force);
    }
    double Get_y(double) const override {return read().effort;}
};

// 仅补充速度切线。实际载荷已由运动副施加，此处广义力恒为零。
// 两侧力作用于同一点，转动广义速度采用各自质心坐标系。
class Tangent final : public motion::MotionLoadCustomMultiple {
    std::shared_ptr<motion::MotionLinkLock> link;
    std::shared_ptr<AxialForce> linear,angular;
    using Col=Eigen::Matrix<double,12,1>;
public:
    Tangent(std::vector<std::shared_ptr<motion::MotionLoadable>>& bodies,
            std::shared_ptr<motion::MotionLinkLock> joint,
            std::shared_ptr<AxialForce> translation,std::shared_ptr<AxialForce> rotation)
        :motion::MotionLoadCustomMultiple(bodies),link(std::move(joint)),
         linear(std::move(translation)),angular(std::move(rotation)) {}
    motion::MotionObj* Clone() const override {return new Tangent(*this);}
    bool IsStiff() override {return true;}
    void LoadIntLoadResidual_Mv(motion::MotionVectorDynamic<>&,const motion::MotionVectorDynamic<>&,double) override {}
    void ComputeQ(motion::MotionState*,motion::MotionStateDelta*) override {load_Q.setZero();}
    void ComputeJacobian(motion::MotionState*,motion::MotionStateDelta*,motion::MotionMatrixRef k,
                         motion::MotionMatrixRef r,motion::MotionMatrixRef m) override {
        k.setZero(); r.setZero(); m.setZero();
        const auto axis=link->GetMarker2()->GetAbsCoord().rot.Rotate(motion::MotionVector<>(0.,0.,1.));
        const auto origin=link->GetMarker1()->GetAbsCoord().pos;
        Col plain=Col::Zero(),spin=Col::Zero();
        int n=0;
        for (const auto& item:loadables) {
            auto* body=dynamic_cast<motion::MotionBody*>(item.get());
            if (!body || n>=12 || item->LoadableGet_ndof_w()!=6) return;
            const auto e=body==link->GetBody1()?axis:-axis;
            plain.segment<3>(n)=e.eigen();
            plain.segment<3>(n+3)=body->TransformDirectionParentToLocal(Vcross(origin-body->GetPos(),e)).eigen();
            spin.segment<3>(n+3)=body->TransformDirectionParentToLocal(e).eigen();
            n+=6;
        }
        if (linear) r.noalias()+=linear->read().resistance*(plain.head(n)*plain.head(n).transpose());
        if (angular) r.noalias()+=angular->read().resistance*(spin.head(n)*spin.head(n).transpose());
    }
};

inline void install(motion::MotionSystem& system,const std::shared_ptr<motion::MotionLinkLock>& link,
                    const std::string& prefix,const motion::measure::CylindricalDamping& cylinder,double speed) {
    const auto fp=link->GetFriction();
    if (fp.use_stiction_constraint || (fp.mu_static==0. && fp.mu_kinetic==0.)) {
        motion::measure::registerJointFriction(system,link,prefix,cylinder);
        return;
    }
    const auto model=motion::measure::jointFriction(*link);
    if (!(speed>0.) || !std::isfinite(speed)) throw std::invalid_argument("摩擦过渡速度必须为正值。");
    if ((model.linear && link->GetForce_Z().IsActive()) || (model.angular && link->GetForce_Rz().IsActive()))
        throw std::invalid_argument("该运动副已定义同向内部载荷，无法叠加摩擦。");
    // 保留径向反力缓存及其回滚机制，关闭原有不连续的非约束干摩擦与公共阻尼。
    link->SetFrictionCoefficients(0.,0.,0.);
    std::shared_ptr<AxialForce> linear,angular;
    auto bind=[&](bool rotation) {
        const double damping=fp.viscous+(rotation?cylinder.torsion_mNmms_rad:cylinder.axial_mNs_mm);
        const Law p{fp.mu_static,fp.mu_kinetic,speed,rotation?fp.radius:1.,damping};
        auto fn=std::make_shared<AxialForce>(link,p,rotation);
        auto& force=rotation?link->GetForce_Rz():link->GetForce_Z();
        force.SetF(1.);force.SetModulationF(fn);force.SetActive(true);
        system.RegisterOutputChannel(prefix+(rotation?".FrictionTorqueZ":".FrictionForceZ"),rotation?"N·mm":"N",
            [fn](const motion::MotionSystem&,double){return .001*fn->read().effort;},
            rotation?"I · J+Z 轴向摩擦力矩":"I · J+Z 轴向摩擦力");
        return fn;
    };
    if (model.linear) linear=bind(false);
    if (model.angular) angular=bind(true);
    system.RegisterOutputChannel(prefix+".RadialLoad","N",
        [link](const motion::MotionSystem&,double){return .001*link->GetFriction().cached_normal_force;},
        "J · XY 径向载荷");
    std::vector<std::shared_ptr<motion::MotionLoadable>> bodies;
    for (auto* source:{link->GetBody1(),link->GetBody2()}) {
        for (const auto& body:system.Get_bodylist()) if (body.get()==source && !body->GetBodyFixed()) {
            std::shared_ptr<motion::MotionLoadable> item=body;
            if (item->LoadableGet_ndof_w()==6) bodies.push_back(item);
            break;
        }
    }
    if (!bodies.empty()) {
        auto loads=std::make_shared<motion::MotionLoadContainer>();
        loads->Add(std::make_shared<Tangent>(bodies,link,linear,angular));
        system.Add(loads);
    }
}
} // namespace MotionOcc::JointSlip
