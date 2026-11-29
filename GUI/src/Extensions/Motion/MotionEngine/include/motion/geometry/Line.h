#ifndef MOTION_C_LINE_H
#define MOTION_C_LINE_H

#include <cmath>

#include "motion/core/FilePS.h"
#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// 基类 for all geometric objects representing lines in 3D space.
/// This is the base for all U-parametric object, implementing Evaluate()
/// that returns a point as a function of the U parameter.
class MotionApi MotionLine : public MotionGeometry {
  protected:
    bool closed;
    int complexityU;

  public:
    MotionLine() : closed(false), complexityU(2) {}
    MotionLine(const MotionLine& source);
    virtual ~MotionLine() {}

    /// "Virtual" copy constructor (covariant return type).
    // virtual MotionLine* Clone() const override { };

    virtual GeometryType GetClassType() const override { return LINE; }

    /// Evaluates a point on the line, given parametric coordinate U.
    /// Parameter U always work in 0..1 range.
    /// Computed value goes into the 'pos' reference.
    /// It must be implemented by inherited classes.
    virtual void Evaluate(MotionVector<>& pos, const double parU) const = 0;

    /// Evaluates a tangent versor, given parametric coordinate.
    /// Parameter U always work in 0..1 range.
    /// Computed value goes into the 'pos' reference.
    /// It could be overridden by inherited classes if a precise solution is
    /// known (otherwise it defaults to 数值 BDF using the Evaluate()
    /// function).
    virtual void Derive(MotionVector<>& dir, const double parU) const;

    /// Tell if the curve is closed
    virtual bool Get_closed() const { return closed; }
    virtual void Set_closed(bool mc) { closed = mc; }

    /// Tell the complexity
    virtual int Get_complexity() const { return complexityU; }
    virtual void Set_complexity(int mc) { complexityU = mc; }

    /// This is a line
    virtual int GetManifoldDimension() const override { return 1; }

    /// Find the parameter resU for the nearest point on curve to "point".
    bool FindNearestLinePoint(MotionVector<>& point, double& resU, double approxU, double tol) const;

    /// Returns curve length. Typical sampling 1..5 (1 already gives correct result with degree1 curves)
    virtual double Length(int sampling) const;

    /// 返回 start point of the line.
    /// By default, evaluates line at U=0.
    virtual MotionVector<> GetEndA() const {
        MotionVector<> pos;
        Evaluate(pos, 0);
        return pos;
    }

    /// 返回 end point of the line.
    /// By default, evaluates line at U=1.
    virtual MotionVector<> GetEndB() const {
        MotionVector<> pos;
        Evaluate(pos, 1);
        return pos;
    }

    /// 返回一个dimensional information on "how much" this curve is similar to another
    /// in its overall shape (does not matter parametrization or start point). Try with 20 samples.
    /// The return value is somewhat the "average distance between the two curves".
    /// Note that the result is affected by "weight" of curves. If it chnges from default 1.0, the
    /// distance estimation is higher/lower (ex: if a curve defines low 'weight' in its central segment,
    /// its CurveCurveDistance from another segment is not much affected by errors near the central segment).
    double CurveCurveDist(MotionLine* compline, int samples) const;

    /// Same as before, but returns "how near" is \a complinesegm to
    /// whatever segment of this line (does not matter the percentual of line).
    /// Again, this is affected by "weight" of curves. If weight changes along curves ->'weighted' distance
    double CurveSegmentDist(MotionLine* complinesegm, int samples) const;

    /// Same as above, but instead of making average of the distances,
    /// these functions return the maximum of the distances...
    double CurveCurveDistMax(MotionLine* compline, int samples) const;
    double CurveSegmentDistMax(MotionLine* complinesegm, int samples) const;

    /// Draw into the current graph viewport of a MotionFile_ps file
    virtual bool DrawPostscript(MotionFile_ps* mfle, int markpoints, int bezier_interpolate);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLine, 0)

}  // end namespace motion

#endif
