#ifndef MOTION_FUNCT_BASE_H
#define MOTION_FUNCT_BASE_H

#include <memory.h>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>

#include "motion/core/ApiCE.h"
#include "motion/core/FilePS.h"
#include "motion/core/Math.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Interface base class for scalar functions of the type:  `y= f(x)`
///
/// The MotionFunction class defines the base class for all Motion
/// functions of type y=f(x), that is scalar functions of an
/// input variable x (usually, the time). MotionFunctions are often
/// used to set time-dependent properties, for example to set
/// motion laws in linear actuators, engines, etc.
/// This base class just represent a constant function of
/// the type y= C.  Inherited classes must override at least the
/// Get_y() method, in order to represent more complex functions.

class MotionApi MotionFunction {
  public:
    /// Enumeration of function types.
    enum FunctionType {
        FUNCT_CUSTOM,
        FUNCT_CONST,
        FUNCT_CONSTACC,
        FUNCT_DERIVE,
        FUNCT_FILLET3,
        FUNCT_INTEGRATE,
        FUNCT_MATLAB,
        FUNCT_MIRROR,
        FUNCT_MOCAP,
        FUNCT_NOISE,
        FUNCT_OPERATION,
        FUNCT_OSCILLOSCOPE,
        FUNCT_POLY,
        FUNCT_POLY345,
        FUNCT_RAMP,
        FUNCT_RECORDER,
        FUNCT_REPEAT,
        FUNCT_SEQUENCE,
        FUNCT_SIGMA,
        FUNCT_SINE,
        FUNCT_LAMBDA
    };

  public:
    MotionFunction() {}
    MotionFunction(const MotionFunction& other) {}
    virtual ~MotionFunction() {}

    /// "Virtual" copy constructor.
    virtual MotionFunction* Clone() const = 0;

    /// 返回 unique function type identifier.
    virtual FunctionType Get_Type() const { return FUNCT_CUSTOM; }

    // THE MOST IMPORTANT MEMBER FUNCTIONS
    // At least Get_y() should be overridden by derived classes.

    /// 返回 y value of the function, at position x.
    virtual double Get_y(double x) const = 0;

    /// 返回 dy/dx derivative of the function, at position x.
    /// Note that inherited classes may also avoid overriding this method,
    /// because this base method already provide a general-purpose 数值 differentiation
    /// to get dy/dx only from the Get_y() function. (however, if the analytical derivative
    /// is known, it may better to implement a custom method).
    virtual double Get_y_dx(double x) const { return ((Get_y(x + BDF_STEP_LOW) - Get_y(x)) / BDF_STEP_LOW); }

    /// 返回 ddy/dxdx double derivative of the function, at position x.
    /// Note that inherited classes may also avoid overriding this method,
    /// because this base method already provide a general-purpose 数值 differentiation
    /// to get ddy/dxdx only from the Get_y() function. (however, if the analytical derivative
    /// is known, it may be better to implement a custom method).
    virtual double Get_y_dxdx(double x) const { return ((Get_y_dx(x + BDF_STEP_LOW) - Get_y_dx(x)) / BDF_STEP_LOW); };

    /// 返回 weight of the function (useful for
    /// applications where you need to mix different weighted MotionFunctions)
    virtual double Get_weight(double x) const { return 1.0; };

    /// 返回一个n estimate of the range of the function argument.
    /// (Can be used for automatic zooming in a GUI)
    virtual void Estimate_x_range(double& xmin, double& xmax) const {
        xmin = 0.0;
        xmax = 1.2;
    }

    /// 返回一个n estimate of the range of the function value.
    /// (Can be used for automatic zooming in a GUI)
    virtual void Estimate_y_range(double xmin, double xmax, double& ymin, double& ymax, int derivate) const;

    /// 返回 function derivative of specified order at the given point.
    /// Note that only order = 0, 1, or 2 is supported.
    virtual double Get_y_dN(double x, int derivate) const;

    /// Update could be implemented by children classes, ex. to launch callbacks
    virtual void Update(const double x) {}

    //
    // Some analysis functions. If derivate=0, they are applied on y(x), if derivate =1, on dy/dx, etc.
    //

    /// Compute the maximum of y(x) in a range xmin-xmax, using a sampling method.
    virtual double Compute_max(double xmin, double xmax, double sampling_step, int derivate) const;
    /// Compute the minimum of y(x) in a range xmin-xmax, using a sampling method.
    virtual double Compute_min(double xmin, double xmax, double sampling_step, int derivate) const;
    /// Compute the mean value of y(x) in a range xmin-xmax, using a sampling method.
    virtual double Compute_mean(double xmin, double xmax, double sampling_step, int derivate) const;
    /// Compute the square mean val. of y(x) in a range xmin-xmax, using sampling.
    virtual double Compute_sqrmean(double xmin, double xmax, double sampling_step, int derivate) const;
    /// Compute the integral of y(x) in a range xmin-xmax, using a sampling method.
    virtual double Compute_int(double xmin, double xmax, double sampling_step, int derivate) const;
    /// Computes the positive acceleration coefficient (inherited classes should customize this).
    virtual double Get_Ca_pos() const { return 0; }
    /// Compute the positive acceleration coefficient (inherited classes should customize this).
    virtual double Get_Ca_neg() const { return 0; }
    /// Compute the speed coefficient (inherited classes must customize this).
    virtual double Get_Cv() const { return 0; }

    // If the function has some handles (mouse-sensible markers on screen), implement these functions

    /// 返回 number of handles of the function
    virtual int HandleNumber() const { return 0; }

    /// 获取 x and y position of handle, given identifier.
    /// If set mode, x and y values are stored. Return false if handle not found.
    virtual bool HandleAccess(int handle_id, double mx, double my, bool set_mode) { return true; }

    /// Method to allow serialization of transient data to archives
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

    /// Plot function in graph space of the MotionFile_ps postscript file
    /// where zoom factor, centering, color, thickness etc. are already defined.
    /// If plotDY=true, plots also the derivative, etc.
    virtual int FilePostscriptPlot(MotionFile_ps* m_file, int plotY, int plotDY, int plotDDY);

    /// Save function as X-Y pairs separated by space, with CR at each pair, into an ASCII file.
    /// The output file can be later loaded into Excel, GnuPlot or other tools.
    /// The function is 'sampled' for nsteps times, from xmin to xmax.
    virtual int FileAsciiPairsSave(MotionStreamOutAscii& m_file, double xmin = 0, double xmax = 1, int msamples = 200);
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction, 0)

}  // end namespace motion

#endif
