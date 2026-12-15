#ifndef MOTION_FUNCT_RAMP_H
#define MOTION_FUNCT_RAMP_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Linear function (like a straight ramp):
/// `y = y0 + x * speed`
class MotionApi MotionFunction_Ramp : public MotionFunction {
  private:
    double y0;
    double ang;

  public:
    MotionFunction_Ramp() : y0(0), ang(1) {}
    MotionFunction_Ramp(double m_y0, double m_ang) : y0(m_y0), ang(m_ang) {}
    MotionFunction_Ramp(const MotionFunction_Ramp& other);
    ~MotionFunction_Ramp() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Ramp* Clone() const override { return new MotionFunction_Ramp(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_RAMP; }

    virtual double Get_y(double x) const override { return (y0 + (x * ang)); }
    virtual double Get_y_dx(double x) const override { return (ang); }
    virtual double Get_y_dxdx(double x) const override { return 0; }

    /// The value for x=0;
    void Set_y0(double m_y0) { y0 = m_y0; }
    double Get_y0() { return y0; }

    /// The angular coefficient.
    void Set_ang(double m_ang) { ang = m_ang; }
    double Get_ang() { return ang; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Ramp, 0)

}  // end namespace motion

#endif
