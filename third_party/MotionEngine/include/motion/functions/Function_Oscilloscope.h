#ifndef MOTION_FUNCT_OSCILLOSCOPE_H
#define MOTION_FUNCT_OSCILLOSCOPE_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Oscilloscope function
///
/// y = interpolation of array of (x,y) data,
///     where (x,y) points must be inserted one
///     after the other, strictly with a fixed dx
///     interval. After a maximum amount of recordable
///     points is reached, the firsts are deleted.
/// Note: differently from MotionFunction_Recorder, this function does not allow
/// not-uniform dx spacing between points, but may be faster and simpler to
/// use in many cases.
class MotionApi MotionFunction_Oscilloscope : public MotionFunction {
  private:
    std::list<double> values;
    double end_x;
    double dx;
    int max_amount;
    int amount;

  public:
    MotionFunction_Oscilloscope() : end_x(0), dx(0.01), max_amount(100), amount(0) {}
    MotionFunction_Oscilloscope(const MotionFunction_Oscilloscope& other);
    ~MotionFunction_Oscilloscope() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Oscilloscope* Clone() const override { return new MotionFunction_Oscilloscope(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_OSCILLOSCOPE; }

    virtual double Get_y(double x) const override;

    /// Add a point at the head (right side of point array).
    /// Note that it is user's responsibility to add points
    /// which are spaced uniformly (by dx) on the X axis!
    /// No checks are done on the correctness of the dx spacing,
    /// except that if you enter a point whose mx is less than the
    /// mx of the one you previously entered, the array is cleared.
    void AddLastPoint(double mx, double my);

    /// Reset the array or recorded points.
    void Reset() {
        values.clear();
        amount = 0;
        end_x = 0;
    }

    /// Access directly the list of points.
    std::list<double>& GetPointList() { return values; }

    /// 获取 dx spacing between recorded points. It is assumed uniform!
    double Get_dx() const { return dx; }
    /// 设置 dx spacing between recorded points. It is assumed uniform!
    void Set_dx(double mdx) { dx = fabs(mdx); }

    /// 获取 maximum amount of points which can be entered (after this,
    /// the first one will be deleted, as in a FIFO)
    int Get_max_amount() const { return max_amount; }
    /// 设置 maximum amount of points which can be entered (after this,
    /// the first one will be deleted, as in a FIFO)
    void Set_max_amount(int mnum) {
        if (mnum > 0)
            max_amount = mnum;
    }

    /// 获取 amount of recorded points
    double Get_amount() const { return amount; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Oscilloscope, 0)

}  // end namespace motion

#endif
