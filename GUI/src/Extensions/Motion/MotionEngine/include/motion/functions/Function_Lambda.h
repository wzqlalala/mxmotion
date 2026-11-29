#ifndef MOTION_FUNCT_LAMBDA_H
#define MOTION_FUNCT_LAMBDA_H

#include "motion/functions/Function_Base.h"
#include "motion/third_party/yafel/DualNumber.hpp"

namespace motion {

/// @addtogroup motion_functions
/// @{

/**
 * \class MotionFunction_Lambda
 *
 * Child of MotionFunction designed to take a C++14 generic lambda as an argument.
 * It provides analytical first and second derivatives via Dual Number forward-mode
 * automatic differentiation, provided by the third party "yafel" finite element library.
 * (https://github.com/tjolsen/YAFEL)
 *
 * Due to the template on the generic lambda type, it is difficult to construct this class in
 * the usual manner. For this reason, a function called "make_MotionFunction_Lambda" has
 * been provided to leverage modern C++ automatic return type deduction.
 *
 * For similar reasons, a utility function called "make_shared_MotionFunction_Lambda"
 * is provided that returns a shared pointer to a heap-allocated MotionFunction_Lambda.
 *
 * Example usage:
 *
 * auto F = make_MotionFunction_Lambda( [](auto x) { return x*x; } );
 *
 * auto Fp = make_shared_MotionFunction_Lambda( [](auto x) { return x*x; } );
 *
 * @tparam LAMBDA Type of generic lambda passed to constructor.
 */
template<typename LAMBDA>
class MotionFunction_Lambda : public MotionFunction
{

private:
    LAMBDA function;


public:

    MotionFunction_Lambda(LAMBDA && _f) : function(_f) {}

    virtual MotionFunction_Lambda* Clone() const override { return new  MotionFunction_Lambda<LAMBDA>(*this); }

    virtual double Get_y(double x) const override { return function(x); }

    virtual double Get_y_dx(double x) const override { return function(yafel::DualNumber<double>(double(x),1.0)).second; }

    virtual double Get_y_dxdx(double x) const override {
        auto X = yafel::make_dual(yafel::make_dual(x));
        X.first.second = 1.0;
        X.second.first = 1.0;
        return function(X).second.second;
    }

    virtual FunctionType Get_Type() const override { return FUNCT_LAMBDA; }
};


/** \brief Create a stack-allocated MotionFunction_Lambda
 *
 * @tparam T Type of generic lambda argument. Not necessary to type manually.
 * @param func Generic lambda
 */
template<typename T>
MotionFunction_Lambda<T> make_MotionFunction_Lambda(T && func) {
    return { std::forward<T>(func) };
}

/** \brief Create a shared pointer to a heap-allocated MotionFunction_Lambda
 *
 * @tparam T Type of generic lambda argument. Not necessary to type manually.
 * @param func Generic lambda
 */
template<typename T>
std::shared_ptr<MotionFunction_Lambda<T>> make_shared_MotionFunction_Lambda(T && func) {
    return motion_types::make_shared<MotionFunction_Lambda<T>>(std::forward<T>(func));
}

/// @} motion_functions

}  // end namespace motion

#endif //MOTION_CHFUNCTION_LAMBDA_H
