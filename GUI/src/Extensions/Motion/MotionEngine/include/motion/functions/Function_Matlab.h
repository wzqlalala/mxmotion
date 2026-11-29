#ifndef MOTION_FUNCT_MATLAB_H
#define MOTION_FUNCT_MATLAB_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Matlab function: `y = matlab evaluation of function y=f(x)`
class MotionApi MotionFunction_Matlab : public MotionFunction {
  private:
    static const int CHF_MATLAB_STRING_LEN = 200;
    char mat_command[CHF_MATLAB_STRING_LEN];  ///< matlab command

  public:
    MotionFunction_Matlab();
    MotionFunction_Matlab(const MotionFunction_Matlab& other);
    ~MotionFunction_Matlab() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Matlab* Clone() const override { return new MotionFunction_Matlab(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_MATLAB; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_Command(const char* m_command) { strcpy(mat_command, m_command); }
    const char* Get_Command() const { return mat_command; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Matlab, 0)

}  // end namespace motion

#endif
