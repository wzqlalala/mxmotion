#ifndef MOTION_FUNCT_SIGMA_H
#define MOTION_FUNCT_SIGMA_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Sigma function:
///   `y = polynomial smooth ramp`
class MotionApi MotionFunction_Sigma : public MotionFunction {
  private:
    double amp;
    double start;
    double end;

  public:
    MotionFunction_Sigma() : amp(1), start(0), end(1) {}
    MotionFunction_Sigma(double m_amp, double m_start, double m_end) : amp(m_amp), start(m_start), end(m_end) {}
    MotionFunction_Sigma(const MotionFunction_Sigma& other);
    ~MotionFunction_Sigma() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Sigma* Clone() const override { return new MotionFunction_Sigma(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_SIGMA; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_start(double m_start) { start = m_start; }
    void Set_end(double m_end) { end = m_end; }
    void Set_amp(double m_amp) { amp = m_amp; }
    double Get_start() const { return start; }
    double Get_end() const { return end; }
    double Get_amp() const { return amp; }

    virtual double Get_Ca_pos() const override { return 6.0; }
    virtual double Get_Ca_neg() const override { return 6.0; }
    virtual double Get_Cv() const override { return 1.5; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Sigma, 0)

}  // end namespace motion

#endif
