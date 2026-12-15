#ifndef MOTION_C_TRI_H
#define MOTION_C_TRI_H

#include <cmath>

#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// A triangle geometric shape for collisions and 可视化.
class MotionApi MotionTriangle : public MotionGeometry {
  public:
    MotionVector<> p1;  ///< first triangle vertex
    MotionVector<> p2;  ///< second triangle vertex
    MotionVector<> p3;  ///< third triangle vertex

  public:
    MotionTriangle() : p1(VNULL), p2(VNULL), p3(VNULL) {}
    MotionTriangle(const MotionVector<>& mp1, const MotionVector<>& mp2, const MotionVector<>& mp3) : p1(mp1), p2(mp2), p3(mp3) {}
    MotionTriangle(const MotionTriangle& source);
    ~MotionTriangle() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionTriangle* Clone() const override { return new MotionTriangle(*this); }

    /// Assignment operator: copy from another triangle
    MotionTriangle& operator=(const MotionTriangle& source);

    virtual GeometryType GetClassType() const override { return TRIANGLE; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    virtual MotionVector<> Baricenter() const override;

    /// This is a surface
    virtual int GetManifoldDimension() const override { return 2; }

    // return false if triangle has almost zero area
    bool IsDegenerated() const;

    // compute triangle normal
    bool Normal(MotionVector<>& N) const;
    MotionVector<> GetNormal() const;

    /// Given point B, computes the distance from this triangle plane,
    /// returning also the projection of point on the plane.
    double PointTriangleDistance(MotionVector<> B,           ///< point to be measured
                                 double& mu,             ///< returns U parametric coord of projection
                                 double& mv,             ///< returns V parametric coord of projection
                                 bool& is_into,          ///< returns true if projection falls on the triangle
                                 MotionVector<>& Bprojected  ///< returns the position of the projected point
    );

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionTriangle, 0)

}  // end namespace motion

#endif
