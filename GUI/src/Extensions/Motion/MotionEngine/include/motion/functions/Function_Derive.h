#ifndef MOTION_FUNCT_DERIVE_H
#define MOTION_FUNCT_DERIVE_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/Function_Const.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Derivative of a function: `y = df/dx`
///
/// Uses a numerical differentiation method to 计算 derivative
/// of a generic function.
class MotionApi MotionFunction_Derive : public MotionFunction {
  private:
    std::shared_ptr<MotionFunction> fa;
    int order;  ///< 1= derive one time, 2= two times, etc.

  public:
    MotionFunction_Derive() : order(1) {}
    MotionFunction_Derive(const MotionFunction_Derive& other);
    ~MotionFunction_Derive() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Derive* Clone() const override { return new MotionFunction_Derive(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_DERIVE; }

    virtual double Get_y(double x) const override;

    void Set_order(int m_order) { order = m_order; }
    int Get_order() { return order; }

    void Set_fa(std::shared_ptr<MotionFunction> m_fa) { fa = m_fa; }
    std::shared_ptr<MotionFunction> Get_fa() { return fa; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Derive, 0)

}  // namespace motion

#endif
