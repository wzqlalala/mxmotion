#ifndef MOTION_FUNCT_CONST_H
#define MOTION_FUNCT_CONST_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Constant function:  `y = C`
class MotionApi MotionFunction_Const : public MotionFunction {

  private:
    double C;

  public:
    MotionFunction_Const() { C = 0; }
    MotionFunction_Const(double y_constant) { C = y_constant; }
    MotionFunction_Const(const MotionFunction_Const& other) { C = other.C; }
    virtual ~MotionFunction_Const() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Const* Clone() const override { return new MotionFunction_Const(*this); }

    /// 返回 y value of the function, at position x.
    virtual FunctionType Get_Type() const override { return FUNCT_CONST; }

    virtual double Get_y(double x) const override { return C; }
    virtual double Get_y_dx(double x) const override { return 0; }
    virtual double Get_y_dxdx(double x) const override { return 0; }

    /// 设置 constant C for the function, y=C.
    void Set_yconst(double y_constant) { C = y_constant; }
    /// 获取 constant C for the function, y=C.
    double Get_yconst() { return C; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Const, 0)

}  // end namespace motion

#endif
