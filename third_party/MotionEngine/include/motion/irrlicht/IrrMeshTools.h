#ifndef MOTION_IRRMESHTOOLS_H
#define MOTION_IRRMESHTOOLS_H

#include <irrlicht.h>

#include "motion/geometry/TriangleMesh.h"
#include "motion/irrlicht/ApiIrr.h"

namespace motion {
namespace irrlicht {

/// @addtogroup irrlicht_module
/// @{

/// Some functions to allow easy creation of meshes for Irrlicht 可视化

/// Create an Irrlicht mesh representing an ellipsoid. 
/// Ellispoid is centered in the origin.
MotionApiIrr irr::scene::IAnimatedMesh* createEllipticalMesh(irr::f32 radiusH,
                                                         irr::f32 radiusV,
                                                         irr::f32 Ylow,
                                                         irr::f32 Yhigh,
                                                         irr::f32 offset,
                                                         irr::u32 polyCountX,
                                                         irr::u32 polyCountY);

/// Create an Irrlicht mesh representing a box. 
/// Box is centered in origin, extending +/- size in each direction.
MotionApiIrr irr::scene::IMesh* createCubeMesh(const irr::core::vector3df& size);

/// Create an Irrlicht mesh representing a cylinder.
/// Cylinder axis is in Y direction, centered in origin. 
/// Cylinder tot length is 2*height, ranging from y=-height to y=+height.
MotionApiIrr irr::scene::IMesh* createCylinderMesh(irr::f32 radius, irr::f32 height, irr::u32 tesselation);

/// Create an Irrlicht mesh representing a capsule.
/// Capsule axis is in Y direction, centered at origin.
/// Capsule total length is radius + 2*hlen + radius.
/// The hemispherical caps and cylindrical segment are all tesselated using numSegR radial segments.
/// The hemispherical caps use numSegV vertical segments each. 
MotionApiIrr irr::scene::IMesh* createCapsuleMesh(irr::f32 radius, irr::f32 hlen, irr::u32 numSegV, irr::u32 numSegR);

/// Create an Irrlicht mesh representing a truncated cone.
/// Truncated cone axis is in Y direction, centered in origin. 
/// Truncated cone tot length is 2*height, ranging from y=-height to y=+height.
MotionApiIrr irr::scene::IMesh* createTruncatedConeMesh(irr::f32 radius_top, irr::f32 radius_low, irr::f32 height, irr::u32 tesselation);

/// Create an Irrlicht mesh representing a cone.
/// Truncated cone axis is in Y direction, centered in origin. 
/// Truncated cone tot length is 2*height, ranging from y=-height to y=+height.
MotionApiIrr irr::scene::IMesh* createConeMesh(irr::f32 radius_low, irr::f32 height, irr::u32 tesselation);

/// This function is based on a modified version of the irrlicht_bullet demo,
/// see  http://www.continuousphysics.com
/// It is used to convert an Irrlicht mesh into a MotionTriangleMesh, which is used
/// for collision detection in Motion.
///
/// ***OBSOLETE***
///
MotionApiIrr void fillChTrimeshFromIrlichtMesh(geometry::MotionTriangleMesh* chTrimesh, irr::scene::IMesh* pMesh);

/// Given a MotionTriangleMesh object, computes an Irrlicht mesh.
/// Note: the MotionTriangleMesh is a 'triangle soup', so no connectivity is used.
/// As a consequence, no Gourad/Phong shading is possible and all triangles will
/// look flat.
///
/// ***OBSOLETE***
///
MotionApiIrr void fillIrlichtMeshFromChTrimesh(irr::scene::IMesh* pMesh,
                                           geometry::MotionTriangleMesh* chTrimesh,
                                           irr::video::SColor clr = irr::video::SColor(255, 255, 255, 255));

/// @} irrlicht_module

}  // end namespace irrlicht
}  // end namespace motion

#endif
