#ifndef MOTION_C_GEOMETRYCOLLIDER_H
#define MOTION_C_GEOMETRYCOLLIDER_H

#include <cmath>

#include "motion/collision/edgetempest/CNarrowPhaseCollider.h"
#include "motion/geometry/Geometry.h"
#include "motion/geometry/Sphere.h"
#include "motion/geometry/Triangle.h"
#include "motion/geometry/Box.h"

namespace motion {
namespace collision {

///
/// Static functions to get contacts between geometry pairs of
/// same or different kinds. These functions are automatically
/// called, for example, by the collision engine when it
/// discovers that two AABB or two OBB intersects: in such a
/// case, the enclosed geometries are tested more precisely using
/// the methods in this class.
///

class MotionGeometryCollider {
  public:
    /// GEOMETRY - GEOMETRY  generic case (dispatches all pair sub cases)
    /// Function which computes collisions between two generic
    /// geometry objects \see MotionGeometry, given relative orientation
    /// of second geometry respect to first.
    /// Run time type checking of geometric object will automatically
    /// call the appropriate functions for triangle-triangle or triangle-sphere
    /// etc. etc cases.
    /// The computed contacts are inserted in the collision arrays of
    /// the MotionNarrowPhaseCollider object \see MotionNarrowPhaseCollider passed as parameter.
    ///   \return number of found contacts
    ///
    static int ComputeCollisions(
        geometry::MotionGeometry& mgeo1,       ///< first geometric primitive
        MotionMatrix33<>* R1,                  ///< absolute rotation of model enclosing first geometric primitive
        Vector* T1,                        ///< absolute position of model enclosing primitive
        geometry::MotionGeometry& mgeo2,       ///< second geometric primitive
        MotionMatrix33<>* R2,                  ///< absolute rotation of model enclosing second geometric primitive
        Vector* T2,                        ///< absolute position of model enclosing second geometric primitive
        MotionNarrowPhaseCollider& mcollider,  ///< reference to a collider to store contacts into
        MotionMatrix33<>* relRot = NULL,  ///< relative rotation of mgeo2 respect to mgeo1, if available (for optimization)
        Vector* relPos = NULL,        ///< relative position of mgeo2 respect to mgeo1, if available (for optimization)
        bool just_intersection =
            false  ///< if true, just report if intersecting (no further calculus on normal, depht, etc.)
        );

    // Following functions are for specific cases of colliding
    // geometries. Using the ComputeCollisions(), one of the following is
    // automatically used.

    /// SPHERE - SPHERE specific case
    ///
    static int ComputeSphereSphereCollisions(
        geometry::MotionSphere& mgeo1,         ///< first sphere
        Vector* c1,                        ///< absolute position of 1st center
        geometry::MotionSphere& mgeo2,         ///< second sphere
        Vector* c2,                        ///< absolute position of 2nd center
        MotionNarrowPhaseCollider& mcollider,  ///< reference to a collider to store contacts into
        bool just_intersection  ///< if true, just report if intersecting (no further calculus on normal, depht, etc.)
        );

    /// SPHERE - TRIANGLE specific case
    ///
    static int ComputeSphereTriangleCollisions(
        geometry::MotionSphere& mgeo1,         ///< sphere
        Vector* c1,                        ///< absolute position of 1st center
        geometry::MotionTriangle& mgeo2,       ///< triangle
        MotionMatrix33<>* R2,                  ///< absolute rotation of 2nd model (with triangle)
        Vector* T2,                        ///< absolute position of 2nd model (with triangle)
        MotionNarrowPhaseCollider& mcollider,  ///< reference to a collider to store contacts into
        bool just_intersection,  ///< if true, just report if intersecting (no further calculus on normal, depht, etc.)
        bool swap_pairs          ///< if true, pairs are reported as Triangle-Sphere (triangle will be the main ref.)
        );

    /// BOX - BOX specific case
    ///
    static int ComputeBoxBoxCollisions(
        geometry::MotionBox& mgeo1,            ///< box 1
        MotionMatrix33<>* R1,                  ///< absolute rotation of 1st model (with box 1)
        Vector* T1,                        ///< absolute position of 1st model (with box 1)
        geometry::MotionBox& mgeo2,            ///< box 2
        MotionMatrix33<>* R2,                  ///< absolute rotation of 2nd model (with box 2)
        Vector* T2,                        ///< absolute position of 2nd model (with box 2)
        MotionNarrowPhaseCollider& mcollider,  ///< reference to a collider to store contacts into
        bool just_intersection  ///< if true, just report if intersecting (no further calculus on normal, depht, etc.)
        );

    /// SPHERE - BOX specific case
    ///
    static int ComputeSphereBoxCollisions(
        geometry::MotionSphere& mgeo1,         ///< sphere
        Vector* c1,                        ///< absolute position of center
        geometry::MotionBox& mgeo2,            ///< box
        MotionMatrix33<>* R2,                  ///< absolute rotation of 2nd model (with box)
        Vector* T2,                        ///< absolute position of 2nd model (with box)
        MotionNarrowPhaseCollider& mcollider,  ///< reference to a collider to store contacts into
        bool just_intersection,  ///< if true, just report if intersecting (no further calculus on normal, depht, etc.)
        bool swap_pairs          ///< if true, pairs are reported as Triangle-Sphere (triangle will be the main ref.)
        );

    /// BOX - TRIANGLE specific case
    ///
    static int ComputeBoxTriangleCollisions(
        geometry::MotionBox& mbox,             ///< box
        MotionMatrix33<>* R1,                  ///< absolute rotation of 1st model (with box)
        Vector* T1,                        ///< absolute position of 1st model (with box)
        geometry::MotionTriangle& mtri,        ///< triangle
        MotionMatrix33<>* R2,                  ///< absolute rotation of 2nd model (with triangle)
        Vector* T2,                        ///< absolute position of 2nd model (with triangle)
        MotionNarrowPhaseCollider& mcollider,  ///< reference to a collider to store contacts into
        bool just_intersection,  ///< if true, just report if intersecting (no further calculus on normal, depht, etc.)
        bool swap_pairs          ///< if true, pairs are reported as Triangle-Box (triangle will be the main ref.)
        );
};

}  // end namespace collision
}  // end namespace motion

#endif
