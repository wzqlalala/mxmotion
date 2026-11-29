#ifndef MOTION_FUNCT_RECORDER_H
#define MOTION_FUNCT_RECORDER_H

#include <iterator>
#include <list>

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

class MotionApi MotionRecPoint {
  public:
    double x;  ///< argument value
    double y;  ///< function value
    double w;  ///< weight

    MotionRecPoint() {}
    MotionRecPoint(double mx, double my, double mw) : x(mx), y(my), w(mw) {}

    void ArchiveOUT(MotionArchiveOut& marchive) {
        marchive << MOTION_NVP(x);
        marchive << MOTION_NVP(y);
        marchive << MOTION_NVP(w);
    }

    void ArchiveIN(MotionArchiveIn& marchive) {
        marchive >> MOTION_NVP(x);
        marchive >> MOTION_NVP(y);
        marchive >> MOTION_NVP(w);
    }
};

/// Recorder function:
///
/// y = interpolation of array of (x,y) data,
///     where (x,y) points can be inserted randomly.
class MotionApi MotionFunction_Recorder : public MotionFunction {
  private:
    std::list<MotionRecPoint> m_points;  ///< the list of points
    mutable std::list<MotionRecPoint>::const_iterator m_last;

  public:
    MotionFunction_Recorder() : m_last(m_points.end()) {}
    MotionFunction_Recorder(const MotionFunction_Recorder& other);
    ~MotionFunction_Recorder() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Recorder* Clone() const override { return new MotionFunction_Recorder(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_RECORDER; }

    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void AddPoint(double mx, double my, double mw = 1);

    void Reset() {
        m_points.clear();
        m_last = m_points.end();
    }

    const std::list<MotionRecPoint>& GetPoints() { return m_points; }

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Recorder, 0)

}  // end namespace motion

#endif
