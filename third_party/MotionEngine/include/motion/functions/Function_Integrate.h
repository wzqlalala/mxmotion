#ifndef MOTION_FUNCT_INTEGRATE_H
#define MOTION_FUNCT_INTEGRATE_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Integral of a function: `y = int{ f(x) dx`
///
/// Uses a numerical quadrature method to 计算 definite integral.
class MotionApi MotionFunction_Integrate : public MotionFunction {
  private:
    std::shared_ptr<MotionFunction> fa;
    int order;  // 1= Integrate one time, 2= two times, etc.
    double C_start;
    double x_start;
    double x_end;
    int num_samples;
    MotionArray<> array_x;

  public:
    MotionFunction_Integrate();
    MotionFunction_Integrate(const MotionFunction_Integrate& other);
    ~MotionFunction_Integrate() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Integrate* Clone() const override { return new MotionFunction_Integrate(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_INTEGRATE; }

    virtual double Get_y(double x) const override;

    void ComputeIntegral();

    void Set_order(int m_order) { order = m_order; }
    int Get_order() const { return order; }

    void Set_num_samples(int m_samples) {
        num_samples = m_samples;
        array_x.setZero(num_samples, 1);
        ComputeIntegral();
    }
    int Get_num_samples() const { return num_samples; }

    void Set_C_start(double m_val) {
        C_start = m_val;
        ComputeIntegral();
    }
    double Get_C_start() const { return C_start; }

    void Set_x_start(double m_val) {
        x_start = m_val;
        ComputeIntegral();
    }
    double Get_x_start() const { return x_start; }

    void Set_x_end(double m_val) {
        x_end = m_val;
        ComputeIntegral();
    }
    double Get_x_end() const { return x_end; }

    /// 设置 function to be integrated
    void Set_fa(std::shared_ptr<MotionFunction> m_fa) {
        fa = m_fa;
        ComputeIntegral();
    }
    std::shared_ptr<MotionFunction> Get_fa() const { return fa; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Integrate, 0)

}  // end namespace motion

#endif
