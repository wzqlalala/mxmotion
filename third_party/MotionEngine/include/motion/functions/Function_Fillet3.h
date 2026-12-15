#ifndef MOTION_FUNCT_FILLET3_H
#define MOTION_FUNCT_FILLET3_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Cubic fillet function (cubic poly with C0 C1 boundary conditions).
///
///  - y1 = y at the beginning
///  - dy1 = y' at the beginning
///  - y2 = y at the end
///  - dy2 = y' at the end
class MotionApi MotionFunction_Fillet3 : public MotionFunction {
  private:
    double end;
    double y1;
    double y2;
    double dy1;
    double dy2;

    double c1, c2, c3, c4;  // used internally...

  public:
    MotionFunction_Fillet3() : end(1), y1(0), y2(0), dy1(0), dy2(0), c1(0), c2(0), c3(0), c4(0) {}
    MotionFunction_Fillet3(const MotionFunction_Fillet3& other);
    ~MotionFunction_Fillet3() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Fillet3* Clone() const override { return new MotionFunction_Fillet3(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_FILLET3; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_end(double m_end) {
        if (m_end < 0)
            m_end = 0;
        end = m_end;
        SetupCoefficients();
    }

    double Get_end() { return end; }

    void SetupCoefficients();

    void Set_y1(double my1) {
        y1 = my1;
        SetupCoefficients();
    }

    void Set_y2(double my2) {
        y2 = my2;
        SetupCoefficients();
    }

    void Set_dy1(double mdy1) {
        dy1 = mdy1;
        SetupCoefficients();
    }

    void Set_dy2(double mdy2) {
        dy2 = mdy2;
        SetupCoefficients();
    }

    double Get_y1() { return y1; }
    double Get_y2() { return y2; }
    double Get_dy1() { return dy1; }
    double Get_dy2() { return dy2; }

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

}  // namespace motion

#endif
