#ifndef MOTION_FUNCT_POLY_H
#define MOTION_FUNCT_POLY_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// POLYNOMIAL FUNCTION:
/// `y = a + bx + cx^2 + dx^3 + ...`
class MotionApi MotionFunction_Poly : public MotionFunction {
  private:
    static const int POLY_COEFF_ARRAY = 6;
    double coeff[POLY_COEFF_ARRAY];  ///< vector of coefficients
    int order;                       ///< 0= const, 1= linear, etc...

  public:
    MotionFunction_Poly();
    MotionFunction_Poly(const MotionFunction_Poly& other);
    ~MotionFunction_Poly() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Poly* Clone() const override { return new MotionFunction_Poly(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_POLY; }
    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_coeff(double m_coeff, int m_ind) {
        if (m_ind >= POLY_COEFF_ARRAY) {
            return;
        }
        coeff[m_ind] = m_coeff;
    }

    void Set_order(int m_order) {
        if (m_order >= POLY_COEFF_ARRAY) {
            m_order = (POLY_COEFF_ARRAY - 1);
        }
        order = m_order;
    }

    double Get_coeff(int m_ind) const {
        if (m_ind >= POLY_COEFF_ARRAY) {
            return 0;
        }
        return coeff[m_ind];
    }

    int Get_order() const { return order; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Poly, 0)

}  // end namespace motion

#endif
