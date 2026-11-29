#ifndef MOTION_FUNCT_SETPOINT_H
#define MOTION_FUNCT_SETPOINT_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Function that returns Y from an externally-provided value,
/// as a ZOH (zero order hold) block. This means that the Y value
/// does NOT change if you call Get_y(double x) with different values
/// of x, unless you keep the setpoint Y updated via multiple
/// calls to SetSetpoint(), for example calling SetSetpoint()
/// at each timestep in the simulation loop.
/// Also first two derivatives (speed, accel.) will persist until
/// next SetSetpoint() call.
/// Function of this class are most often functions of time.
class MotionApi MotionFunction_Setpoint : public MotionFunction {
  private:
    double Y;
    double Y_dx;
    double Y_dxdx;
    double last_x;
    double last_Y;
    double last_Y_dx;

  public:
    MotionFunction_Setpoint() {
        Y = 0;
        Y_dx = 0;
        Y_dxdx = 0;
        last_x = 0;
        last_Y = 0;
        last_Y_dx = 0;
    }

    MotionFunction_Setpoint(const MotionFunction_Setpoint& other) {
        Y = other.Y;
        Y_dx = other.Y_dx;
        Y_dxdx = other.Y_dxdx;
        last_x = other.last_x;
        last_Y = other.last_Y;
        last_Y_dx = other.last_Y_dx;
    }
    virtual ~MotionFunction_Setpoint() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Setpoint* Clone() const override { return new MotionFunction_Setpoint(*this); }

    virtual double Get_y(double x) const override { return Y; }
    virtual double Get_y_dx(double x) const override { return Y_dx; }
    virtual double Get_y_dxdx(double x) const override { return Y_dxdx; }

    /// 设置 setpoint, and compute its derivatives (speed, acceleration) automatically
    /// by backward differentiation (only if x is called at increasing small steps).
    /// All values will persist indefinitely until next call.
    virtual void SetSetpoint(double setpoint, double x);

    /// 设置 setpoint, and also its derivatives.
    /// All values will persist indefinitely until next call.
    virtual void SetSetpointAndDerivatives(double setpoint, double setpoint_dx, double setpoint_dxdx) {
        Y = setpoint;
        Y_dx = setpoint_dx;
        Y_dxdx = setpoint_dxdx;
    }

    /// 获取 last set setpoint
    double GetSetpoint() { return Y; }

    /// Update could be implemented by children classes, ex. to launch callbacks
    virtual void Update(const double x) override {}

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionFunction_Setpoint, 0)

/// Interface for functions that uses a callback to return a Y value,
/// as a ZOH (zero order hold) block. This means that the Y value
/// does NOT change if you call Get_y(double x) with different values
/// of x, unless you keep the setpoint Y updated via multiple
/// callback calls.
/// Also first two derivatives (speed, accel.) will persist until
/// next SetSetpoint() call.
/// To use this: you must inherit from this class and you must implement
/// the SetpointCallback() function.

class MotionApi MotionFunction_SetpointCallback : public MotionFunction_Setpoint {
  public:
    MotionFunction_SetpointCallback() {}

    MotionFunction_SetpointCallback(const MotionFunction_SetpointCallback& other) {}

    virtual ~MotionFunction_SetpointCallback() {}

    /// You MUST implement this in inherited classes, by returning Y as a function of x.
    /// 设置 setpoint, and compute its derivatives (speed, acceleration) automatically
    /// by backward differentiation (only if x is called at increasing small steps).
    /// All values will persist indefinitely until next call.
    virtual double SetpointCallback(const double x) = 0;

    /// Calling this will invoke the callback
    virtual void Update(const double x) override {
        // invokes callback
        double y = SetpointCallback(x);
        // changes the setpoint and also computes derivatives by BDF
        SetSetpoint(y, x);
    };
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_SetpointCallback, 0)

}  // end namespace motion

#endif
