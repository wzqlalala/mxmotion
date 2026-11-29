#ifndef MOTION_C_LINENURBS_H
#define MOTION_C_LINENURBS_H

#include <cmath>
#include <vector>

#include "motion/geometry/Line.h"
#include "motion/geometry/BasisToolsNurbs.h"

namespace motion {
namespace geometry {

/// Geometric object representing a NURBS spline.
class MotionApi MotionLineNurbs : public MotionLine {
  public:
    std::vector<MotionVector<> > points;
    MotionVectorDynamic<> weights;
    MotionVectorDynamic<> knots;
    int p;

  public:
    /// Constructor. By default, a segment (order = 1, two points on X axis, at -1, +1)
    MotionLineNurbs();

    /// Constructor from a given array of control points. Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    /// If the weights are not provided, a constant weight vector is made.
    MotionLineNurbs(
        int morder,                         ///< order p: 1= linear, 2=quadratic, etc.
        std::vector<MotionVector<> >& mpoints,  ///< control points, size n. Required: at least n >= p+1
        MotionVectorDynamic<>* mknots = 0,  ///< knots, size k. Required k=n+p+1. If not provided, initialized to uniform.
        MotionVectorDynamic<>* weights = 0  ///< weights, size w. Required w=n. If not provided, all weights as 1.
    );

    MotionLineNurbs(const MotionLineNurbs& source);
    ~MotionLineNurbs() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLineNurbs* Clone() const override { return new MotionLineNurbs(*this); }

    virtual int Get_complexity() const override { return (int)points.size(); }

    /// Evaluates a point on the line, given parametric coordinate U.
    /// Parameter U always work in 0..1 range, even if knots are not in 0..1 range.
    /// So if you want to use u' in knot range, use ComputeUfromKnotU().
    /// Computed value goes into the 'pos' reference.
    /// It must be implemented by inherited classes.
    virtual void Evaluate(MotionVector<>& pos, const double parU) const override;

    /// Evaluates a tangent versor, given parametric coordinate.
    /// Parameter U always work in 0..1 range.
    /// Computed value goes into the 'pos' reference.
    virtual void Derive(MotionVector<>& dir, const double parU) const override;

    // NURBS specific functions

    /// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert u->U,
    /// where u is in knot range, calling this:
    double ComputeUfromKnotU(const double u) const {
        return (u - knots(p)) / (knots(knots.size() - 1-p) - knots(p));
    }
    /// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert U->u,
    /// where u is in knot range, calling this:
    double ComputeKnotUfromU(const double U) const {
        return U * (knots(knots.size() - 1-p) - knots(p)) + knots(p);
    }

    /// Access the points
    std::vector<MotionVector<> >& Points() { return points; }

    /// Access the weights
    MotionVectorDynamic<>& Weights() { return weights; }

    /// Access the knots
    MotionVectorDynamic<>& Knots() { return knots; }

    /// 获取 order of spline
    int GetOrder() { return p; }

    /// Initial easy setup from a given array of control points. Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    /// If the weights are not provided, a constant weight vector is made.
    virtual void SetupData(
        int morder,                         ///< order p: 1= linear, 2=quadratic, etc.
        std::vector<MotionVector<> >& mpoints,  ///< control points, size n. Required: at least n >= p+1
        MotionVectorDynamic<>* mknots = 0,  ///< knots, size k. Required k=n+p+1. If not provided, initialized to uniform.
        MotionVectorDynamic<>* weights = 0  ///< weights, size w. Required w=n. If not provided, all weights as 1.
    );

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionLineNurbs, 0)

}  // end namespace motion

#endif
