#ifndef MOTION_FUNCT_MIRROR_H
#define MOTION_FUNCT_MIRROR_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/Function_Const.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Mirror function:   `y = __/\__`
/// Mirrors a function about a vertical axis.
class MotionApi MotionFunction_Mirror : public MotionFunction {
  private:
    std::shared_ptr<MotionFunction> fa;
    double mirror_axis;  ///< symmetry axis position on x

  public:
    MotionFunction_Mirror();
    MotionFunction_Mirror(const MotionFunction_Mirror& other);
    ~MotionFunction_Mirror() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Mirror* Clone() const override { return new MotionFunction_Mirror(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_MIRROR; }

    virtual double Get_y(double x) const override;

    void Set_mirror_axis(double m_axis) { mirror_axis = m_axis; }
    double Get_mirror_axis() { return mirror_axis; }

    void Set_fa(std::shared_ptr<MotionFunction> m_fa) { fa = m_fa; }
    std::shared_ptr<MotionFunction> Get_fa() { return fa; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Mirror, 0)

}  // end namespace motion

#endif
