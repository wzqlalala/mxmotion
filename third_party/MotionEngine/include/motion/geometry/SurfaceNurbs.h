#ifndef MOTION_C_SURFACENURBS_H
#define MOTION_C_SURFACENURBS_H

#include <cmath>
#include <vector>

#include "motion/geometry/Surface.h"
#include "motion/geometry/BasisToolsNurbs.h"

namespace motion {
namespace geometry {

/// Geometric object representing a NURBS surface.
class MotionApi MotionSurfaceNurbs : public MotionSurface {
  public:
    MotionMatrixDynamic<MotionVector<> > points;
    MotionMatrixDynamic<> weights;
    MotionVectorDynamic<> knots_u;
    MotionVectorDynamic<> knots_v;
    int p_u;
    int p_v;

  public:
    /// Constructor. By default, a segment (order = 1, two points on X axis, at -1, +1)
    MotionSurfaceNurbs();

    /// Constructor from a given array of control points. Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    /// If the weights are not provided, a constant weight vector is made.
    MotionSurfaceNurbs(int morder_u,  ///< order pu: 1= linear, 2=quadratic, etc.
                   int morder_v,  ///< order pv: 1= linear, 2=quadratic, etc.
                   MotionMatrixDynamic<MotionVector<>>& mpoints,  ///< control points, size nuxnv. Required: nu at least pu+1, same for v
                   MotionVectorDynamic<>* mknots_u = 0,  ///< knots, size ku. Required ku=nu+pu+1. If not provided, initialized to uniform.
                   MotionVectorDynamic<>* mknots_v = 0,  ///< knots, size kv. Required ku=nu+pu+1. If not provided, initialized to uniform.
                   MotionMatrixDynamic<>* weights = 0  ///< weights, size nuxnv. If not provided, all weights as 1.
    );

    MotionSurfaceNurbs(const MotionSurfaceNurbs& source);
    ~MotionSurfaceNurbs() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionSurfaceNurbs* Clone() const override { return new MotionSurfaceNurbs(*this); }

    // virtual int Get_complexity() const override { return points.GetRows(); }

    /// Evaluates a point on the line, given parametric coordinate U.
    /// Parameter U always work in 0..1 range, even if knots are not in 0..1 range.
    /// So if you want to use u' in knot range, use ComputeUfromKnotU().
    /// Computed value goes into the 'pos' reference.
    /// It must be implemented by inherited classes.
    virtual void Evaluate(MotionVector<>& pos, const double parU, const double parV) const override;

    /// Evaluates normal
    // virtual void Normal(MotionVector<>& dir, const double parU) const override;

    // NURBS specific functions

    /// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert u->U,
    /// where u is in knot range, calling this:
    double ComputeUfromKnotU(const double u) const {
        return (u - knots_u(p_u)) / (knots_u(knots_u.size() - 1-p_u) - knots_u(p_u));
    }
    /// When using Evaluate() etc. you need U parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert U->u,
    /// where u is in knot range, calling this:
    double ComputeKnotUfromU(const double U) const {
        return U * (knots_u(knots_u.size() - 1-p_u) - knots_u(p_u)) + knots_u(p_u);
    }

    /// When using Evaluate() etc. you need V parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert v->V,
    /// where v is in knot range, calling this:
    double ComputeVfromKnotV(const double v) const {
        return (v - knots_v(p_v)) / (knots_v(knots_v.size() - 1-p_v) - knots_v(p_v));
    }
    /// When using Evaluate() etc. you need V parameter to be in 0..1 range,
    /// but knot range is not necessarily in 0..1. So you can convert V->v,
    /// where v is in knot range, calling this:
    double ComputeKnotVfromV(const double V) const {
        return V * (knots_v(knots_v.size() - 1-p_v) - knots_v(p_v)) + knots_v(p_v);
    }

    /// Access the points
    MotionMatrixDynamic<MotionVector<> >& Points() { return points; }

    /// Access the weights
    MotionMatrixDynamic<>& Weights() { return weights; }

    /// Access the U knots
    MotionVectorDynamic<>& Knots_u() { return knots_u; }

    /// Access the U knots
    MotionVectorDynamic<>& Knots_v() { return knots_v; }

    /// 获取 order in u direction
    int GetOrder_u() { return p_u; }

    /// 获取 order in v direction
    int GetOrder_v() { return p_v; }

    /// Initial easy setup from a given array of control points. Input data is copied.
    /// If the knots are not provided, a uniformly spaced knot vector is made.
    /// If the weights are not provided, a constant weight vector is made.
    virtual void SetupData(int morder_u,  ///< order pu: 1= linear, 2=quadratic, etc.
                           int morder_v,  ///< order pv: 1= linear, 2=quadratic, etc.
                           MotionMatrixDynamic<MotionVector<> >&
                               mpoints,  ///< control points, size nuxnv. Required: at least nu >= pu+1, same for v
                           MotionVectorDynamic<>* mknots_u =
                               0,  ///< knots u, size ku. Required ku=nu+pu+1. If not provided, initialized to uniform.
                           MotionVectorDynamic<>* mknots_v =
                               0,  ///< knots v, size kv. Required ku=nu+pu+1. If not provided, initialized to uniform.
                           MotionMatrixDynamic<>* weights = 0  ///< weights, size nuxnv. If not provided, all weights as 1.
    );

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionSurfaceNurbs, 0)

}  // end namespace motion

#endif
