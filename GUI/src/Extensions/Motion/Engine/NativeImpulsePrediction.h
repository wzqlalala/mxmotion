#pragma once
#include "motion/physics/System.h"
#include "motion/timestepper/Timestepper.h"
#include <limits>
#include <memory>

namespace MotionOcc {

// 旧运行库的隐式速度积分把预测态的 hF 当作迭代残差，可能在首次校正前
// 直接返回。与新版核心保持一致，仅精确平衡的预测态可跳过第一轮校正。
// 首次求解校正方程之前还原用户容差，不重写积分方程，也不改变后续收敛条件。
struct NativeImpulsePrediction {
    virtual void finishPrediction() = 0;
protected:
    ~NativeImpulsePrediction() = default;
};

template<class Step>
class NativeImpulseStep final : public Step, public NativeImpulsePrediction {
public:
    explicit NativeImpulseStep(const Step& source) : Step(source) {}

    void Advance(double dt) override {
        originalS = this->abstolS;
        originalL = this->abstolL;
        predicting = true;
        const auto nonzero = std::numeric_limits<double>::min();
        this->SetAbsTolerances(nonzero, nonzero);
        struct Restore {
            NativeImpulseStep& step;
            ~Restore() { step.finishPrediction(); }
        } restore{*this};
        Step::Advance(dt);
    }

    void finishPrediction() override {
        if (!predicting) return;
        this->SetAbsTolerances(originalS, originalL);
        predicting = false;
    }

private:
    double originalS = 0., originalL = 0.;
    bool predicting = false;
};

inline void guardImpulsePrediction(motion::MotionSystem& system) {
    using Euler = motion::MotionTimestepperEulerImplicit;
    using Trapezoidal = motion::MotionTimestepperTrapezoidal;
    const auto step = system.GetTimestepper();
    if (!step) return;
    // 保留已有自定义积分器的虚函数行为。
    if (typeid(*step) == typeid(Euler))
        system.SetTimestepper(std::make_shared<NativeImpulseStep<Euler>>(*static_cast<const Euler*>(step.get())));
    else if (typeid(*step) == typeid(Trapezoidal))
        system.SetTimestepper(std::make_shared<NativeImpulseStep<Trapezoidal>>(*static_cast<const Trapezoidal*>(step.get())));
}
} // namespace MotionOcc
