#ifndef MOTION_SHAFTSTORQUECONVERTER_H
#define MOTION_SHAFTSTORQUECONVERTER_H

#include "motion/functions/Function.h"
#include "motion/physics/ShaftsCouple.h"

namespace motion {

/// 类： defining a torque converter between two one-degree-of-freedom parts;
/// i.e., shafts that can be used to build 1D models of powertrains. Note that is
/// not inherited from MotionShaftsTorqueBase, because it requires a third part: the stator.
/// The torque converter multiplies the input torque if there is slippage between input
/// and output, then the multiplicative effect becomes closer to unity when the slippage
/// is almost null; so it is similar to a variable-transmission-ratio gearbox, and just
/// like any gearbox it requires a truss (the 'stator') that gets some torque.
/// When the vehicle is coasting, the stator is always inactive, then the output torque
/// cannot be increased.
/// Note: it can work only in a given direction.

class MotionApi MotionShaftsTorqueConverter : public MotionPhysicsItem {
  private:
    MotionShaft* shaft1;
    MotionShaft* shaft2;
    MotionShaft* shaft_stator;

    double torque_in;
    double torque_out;

    std::shared_ptr<MotionFunction> K;
    std::shared_ptr<MotionFunction> T;

    bool state_warning_reverseflow;
    bool state_warning_wrongimpellerdirection;

  public:
    MotionShaftsTorqueConverter();
    MotionShaftsTorqueConverter(const MotionShaftsTorqueConverter& other);
    ~MotionShaftsTorqueConverter() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsTorqueConverter* Clone() const override { return new MotionShaftsTorqueConverter(*this); }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 0; }

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system solver)

    virtual void VariablesFbLoadForces(double factor) override;

    /// Use this function after torque converter creation, to initialize it, given
    /// input and output shafts to join (plus the stator shaft, that should be fixed).
    /// Each shaft must belong to the same MotionSystem.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,       ///< input shaft
                    std::shared_ptr<MotionShaft> mshaft2,       ///< output shaft
                    std::shared_ptr<MotionShaft> mshaft_stator  ///< stator shaft (often fixed)
    );

    /// 获取 input shaft
    MotionShaft* GetShaftInput() { return shaft1; }
    /// 获取 output shaft
    MotionShaft* GetShaftOutput() { return shaft2; }
    /// 获取 stator shaft (the truss)
    MotionShaft* GetShaftStator() { return shaft_stator; }

    /// 设置 capacity factor curve, function of speed ratio R.
    /// It is K(R)= input speed / square root of the input torque.
    /// Units: (rad/s) / sqrt(Nm)
    void SetCurveCapacityFactor(std::shared_ptr<MotionFunction> mf) { K = mf; }
    /// 获取 capacity factor curve.
    std::shared_ptr<MotionFunction> GetCurveCapacityFactor() { return K; }

    /// 设置 torque ratio curve, function of speed ratio R.
    /// It is T(R) = (output torque) / (input torque)
    void SetCurveTorqueRatio(std::shared_ptr<MotionFunction> mf) { T = mf; }
    /// 获取 torque ratio curve.
    std::shared_ptr<MotionFunction> GetCurveTorqueRatio() { return T; }

    /// 获取 torque applied to the input shaft
    double GetTorqueReactionOnInput() const { return torque_in; }

    /// 获取 torque applied to the output shaft
    double GetTorqueReactionOnOutput() const { return torque_out; }

    /// 获取 torque applied to the stator shaft (the truss)
    double GetTorqueReactionOnStator() const { return -torque_out - torque_in; }

    /// 获取 actual peed ratio, as output speed / input speed.
    /// Assumes output has same direction as input, and slower than input
    /// otherwise exchanges input and output.
    /// For speed ratio = 0, complete slippage, for ratio=1 perfect locking.
    double GetSpeedRatio() const;

    /// 获取 actual slippage, for slippage = 1 complete slippage,
    /// for slippage = 0 perfect locking.
    double GetSlippage() const { return 1.0 - GetSpeedRatio(); }

    /// State warning, at last update. Tell if the torque converter is working
    /// in reverse power flow, i.e. the output turbine is running faster than
    /// input impeller shaft.
    bool StateWarningReverseFlow() { return state_warning_reverseflow; }

    /// State warning, at last update. Tell if the torque converter is working
    /// with the input shaft in the reverse direction (negative speed).
    /// This is considered an abnormal behavior, and torques are forced to zero.
    bool StateWarningWrongImpellerDirection() { return state_warning_wrongimpellerdirection; }

    /// Update all auxiliary data of the gear transmission at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsTorqueConverter, 0)

}  // end namespace motion

#endif
