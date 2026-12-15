#ifndef MOTION_FUNCT_SINE_H
#define MOTION_FUNCT_SINE_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Sine function
/// `y = sin (phase + w*x )` where w=2*PI*freq
class MotionApi MotionFunction_Sine : public MotionFunction {
  private:
    double amp;
    double phase;
    double freq;
    double w;

  public:
    MotionFunction_Sine() : amp(1), phase(0), freq(1), w(2 * MOTION_PI) {}
    MotionFunction_Sine(double m_phase, double m_freq, double m_amp)
        : amp(m_amp), phase(m_phase), freq(m_freq), w(2 * MOTION_PI * m_freq) {}
    MotionFunction_Sine(const MotionFunction_Sine& other);
    ~MotionFunction_Sine() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Sine* Clone() const override { return new MotionFunction_Sine(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_SINE; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_phase(double m_phase) { phase = m_phase; };
    void Set_freq(double m_freq) {
        freq = m_freq;
        w = 2 * MOTION_PI * freq;
    }
    void Set_w(double m_w) {
        w = m_w;
        freq = w / (2 * MOTION_PI);
    }
    void Set_amp(double m_amp) { amp = m_amp; }

    double Get_phase() const { return phase; }
    double Get_freq() const { return freq; }
    double Get_w() const { return w; }
    double Get_amp() const { return amp; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

}  // end namespace motion

#endif
