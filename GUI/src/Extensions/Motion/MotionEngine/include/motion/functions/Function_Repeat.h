#ifndef MOTION_FUNCT_REPEAT_H
#define MOTION_FUNCT_REPEAT_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/Function_Const.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Repeat function:
///     `y = __/__/__/`
///
/// Repeats a 'window' of a function, periodically.
/// Evaluates a fa(t) function as:
///
///   fa(t) = fa(window_start + mod(t + window_phase, window_length))
///
/// Note: for infinite window_length and zero window_start, you can use
/// window_phase to simply 'translate' the function on abscissa.
class MotionApi MotionFunction_Repeat : public MotionFunction {
  private:
    double window_start;   ///< window begin position
    double window_length;  ///< window length
    double window_phase;   ///< window phase
    std::shared_ptr<MotionFunction> fa;

  public:
    MotionFunction_Repeat();
    MotionFunction_Repeat(const MotionFunction_Repeat& other);
    ~MotionFunction_Repeat() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Repeat* Clone() const override { return new MotionFunction_Repeat(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_REPEAT; }

    virtual double Get_y(double x) const override;

    void Set_window_start(double m_v) { window_start = m_v; }
    double Get_window_start() const { return window_start; }

    void Set_window_length(double m_v) { window_length = m_v; }
    double Get_window_length() const { return window_length; }

    void Set_window_phase(double m_v) { window_phase = m_v; }
    double Get_window_phase() const { return window_phase; }

    void Set_fa(std::shared_ptr<MotionFunction> m_fa) { fa = m_fa; }
    std::shared_ptr<MotionFunction> Get_fa() { return fa; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Repeat, 0)

}  // end namespace motion

#endif
