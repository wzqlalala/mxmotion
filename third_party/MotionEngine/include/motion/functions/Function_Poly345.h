#ifndef MOTION_FUNCT_POLY345_H
#define MOTION_FUNCT_POLY345_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Ramp function, as a 3-4-5 polynomial:
///
///   - h   = height, amount of displacement
///   - end = duration of motion,
class MotionApi MotionFunction_Poly345 : public MotionFunction {
  private:
    double h;
    double end;

  public:
    MotionFunction_Poly345() : h(1), end(1) {}
    MotionFunction_Poly345(double m_h, double m_end);
    MotionFunction_Poly345(const MotionFunction_Poly345& other);
    ~MotionFunction_Poly345() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Poly345* Clone() const override { return new MotionFunction_Poly345(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_POLY345; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_end(double m_end) {
        if (m_end < 0)
            m_end = 0;
        end = m_end;
    }
    void Set_h(double m_h) { h = m_h; }

    double Get_end() const { return end; }
    double Get_h() const { return h; }

    virtual double Get_Ca_pos() const override { return 5.8; }
    virtual double Get_Ca_neg() const override { return 5.8; }
    virtual double Get_Cv() const override { return 1.9; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override {
        xmin = 0.0;
        xmax = end;
    }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Poly345, 0)

}  // end namespace motion

#endif
