#ifndef MOTION_FUNCT_OPERATION_H
#define MOTION_FUNCT_OPERATION_H

#include "motion/functions/Function_Base.h"
#include "motion/functions/Function_Const.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Operation between functions:
///
/// math operation between A and  B operands
///   - fa = first operand function
///   - fb = second operand function
class MotionApi MotionFunction_Operation : public MotionFunction {
  public:
    MotionFunction_Operation();
    MotionFunction_Operation(const MotionFunction_Operation& other);
    ~MotionFunction_Operation() {}

    /// Type of operation.
    enum eChOperation {
        MotionOP_ADD = 0,
        MotionOP_SUB,
        MotionOP_MUL,
        MotionOP_DIV,
        MotionOP_POW,
        MotionOP_MAX,
        MotionOP_MIN,
        MotionOP_MODULO,
        MotionOP_FABS,
        MotionOP_FUNCT,
    };

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Operation* Clone() const override { return new MotionFunction_Operation(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_OPERATION; }

    virtual double Get_y(double x) const override;

    void Set_optype(eChOperation m_op) { op_type = m_op; }
    eChOperation Get_optype() { return op_type; }

    void Set_fa(std::shared_ptr<MotionFunction> m_fa) { fa = m_fa; }
    std::shared_ptr<MotionFunction> Get_fa() { return fa; }

    void Set_fb(std::shared_ptr<MotionFunction> m_fb) { fb = m_fb; }
    std::shared_ptr<MotionFunction> Get_fb() { return fb; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    /// @cond
    MOTION_ENUM_MAPPER_BEGIN(eChOperation);
    MOTION_ENUM_VAL(MotionOP_ADD);
    MOTION_ENUM_VAL(MotionOP_SUB);
    MOTION_ENUM_VAL(MotionOP_MUL);
    MOTION_ENUM_VAL(MotionOP_DIV);
    MOTION_ENUM_VAL(MotionOP_POW);
    MOTION_ENUM_VAL(MotionOP_MAX);
    MOTION_ENUM_VAL(MotionOP_MIN);
    MOTION_ENUM_VAL(MotionOP_MODULO);
    MOTION_ENUM_VAL(MotionOP_FABS);
    MOTION_ENUM_VAL(MotionOP_FUNCT);
    MOTION_ENUM_MAPPER_END(eChOperation);
    /// @endcond

  private:
    std::shared_ptr<MotionFunction> fa;
    std::shared_ptr<MotionFunction> fb;
    eChOperation op_type;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Operation, 0)

}  // end namespace motion

#endif
