#ifndef MOTION_C_GEOMETRY
#define MOTION_C_GEOMETRY

#include <memory>
#include <limits>

#include "motion/core/ApiCE.h"
#include "motion/core/Math.h"

namespace motion {

/// Namespace for classes which represent basic geometric objects
namespace geometry {

/// @addtogroup motion_geometry
/// @{

/// 基类 for geometric objects used for collisions and 可视化.
class MotionApi MotionGeometry {
  public:
    /// Enumeration of geometric objects
    enum GeometryType {
        NONE,
        SPHERE,
        BOX,
        CYLINDER,
        TRIANGLE,
        CAPSULE,
        CONE,
        LINE,
        LINE_ARC,
        LINE_BEZIER,
        LINE_CAM,
        LINE_PATH,
        LINE_POLY,
        LINE_SEGMENT,
        ROUNDED_BOX,
        ROUNDED_CYLINDER,
        ROUNDED_CONE,
        TRIANGLEMESH,
        TRIANGLEMESH_CONNECTED,
        TRIANGLEMESH_SOUP
    };

  public:
    MotionGeometry() {}
    MotionGeometry(const MotionGeometry& source) {}
    virtual ~MotionGeometry() {}

    /// "Virtual" copy constructor.
    virtual MotionGeometry* Clone() const = 0;

    virtual GeometryType GetClassType() const { return NONE; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    /// The default implementation returns a bounding box with zeros dimensions.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const;

    /// Enlarge the given existing bounding box with the bounding box of this object.
    void InflateBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const;

    /// 返回 radius of a bounding sphere for this geometry.
    /// The default implementation returns the radius of a sphere bounding the geometry bounding box, which is not always the tightest possible.
    virtual double GetBoundingSphereRadius() const;

    /// Compute center of mass
    virtual MotionVector<> Baricenter() const { return VNULL; }

    /// 返回 dimension of the geometry
    /// (0=point, 1=line, 2=surface, 3=solid)
    virtual int GetManifoldDimension() const { return 0; }

    /// Generic update of internal data. 
    virtual void Update() {}

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);
};

/// @} motion_geometry

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionGeometry, 0)

}  // end namespace motion

#endif
