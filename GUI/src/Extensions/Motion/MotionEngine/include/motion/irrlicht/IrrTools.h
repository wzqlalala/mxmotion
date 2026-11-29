#ifndef MOTION_IRRTOOLS_H
#define MOTION_IRRTOOLS_H

#include <vector>
#include <irrlicht.h>

#include "motion/core/Coordsys.h"
#include "motion/core/Matrix.h"
#include "motion/core/Vector.h"
#include "motion/core/Frame.h"
#include "motion/assets/VisualMaterial.h"
#include "motion/functions/Function_Base.h"
#include "motion/physics/System.h"

#include "motion/irrlicht/ApiIrr.h"

namespace irr {
namespace core {

/// 工具函数 class to convert a Motion vector into an Irrlicht vector3df.
class MotionApiIrr vector3dfCH : public vector3df {
  public:
    vector3dfCH(const motion::MotionVector<>& mch);
};

/// 工具函数 class to convert a Motion frame into an Irrlicht transform.
class MotionApiIrr matrix4CH : public matrix4 {
  public:
    matrix4CH(const motion::MotionCoordsys<>& csys);
    matrix4CH(const motion::MotionFrame<>& frame);
};

}  // end namespace core
}  // end namespace irr

// -----------------------------------------------------------------------------

namespace motion {
namespace irrlicht {

// Forward declaration
class MotionVisualSystemIrrlicht;

/// @addtogroup irrlicht_module
/// @{

enum class ContactsDrawMode {
    CONTACT_NORMALS = 0,  // draw normals
    CONTACT_DISTANCES,    // draw lines connecting two contact points
    CONTACT_FORCES_N,     // draw contact forces (only normal component) applied to 2nd body
    CONTACT_FORCES,       // draw contact forces applied to 2nd body
    CONTACT_NONE          // draw nothing
};

enum class ContactsLabelMode {
    CONTACT_DISTANCES_VAL,  // print distance
    CONTACT_FORCES_VAL,     // print contact forces modulus
    CONTACT_FORCES_N_VAL,   // print contact forces (only normal component)
    CONTACT_FORCES_T_VAL,   // print contact forces (only tangential component)
    CONTACT_TORQUES_VAL,    // print contact torques modulus
    CONTACT_TORQUES_S_VAL,  // print contact torques modulus (only spinning component)
    CONTACT_TORQUES_R_VAL,  // print contact torques modulus (only rolling component)
    CONTACT_NONE_VAL        // print nothing
};

enum class LinkDrawMode {
    LINK_REACT_FORCE = 0,  // draw reaction force
    LINK_REACT_TORQUE,     // draw reaction torque
    LINK_NONE              // draw nothing
};

enum class LinkLabelMode {
    LINK_REACT_FORCE_VAL = 0,  // print reaction force modulus
    LINK_REACT_FORCE_X,        // print reaction force x
    LINK_REACT_FORCE_Y,        // print reaction force y
    LINK_REACT_FORCE_Z,        // print reaction force z
    LINK_REACT_TORQUE_VAL,     // print reaction torque modulus
    LINK_REACT_TORQUE_X,       // print reaction torque x
    LINK_REACT_TORQUE_Y,       // print reaction torque y
    LINK_REACT_TORQUE_Z,       // print reaction torque z
    LINK_NONE_VAL              // draw nothing
};

namespace tools {

/// Convert a MotionColor to an Irrlicht SColorf.
MotionApiIrr irr::video::SColorf ToIrrlichtSColorf(const MotionColor& col);

/// Convert an RGB set and an opacity value to an Irrlicht SColor.
MotionApiIrr irr::video::SColor ToIrrlichtSColor(const MotionColor& col, float alpha = 1.0);

/// Convert a MotionVisualMaterial to an Irrlicht material.
MotionApiIrr irr::video::SMaterial ToIrrlichtMaterial(std::shared_ptr<MotionVisualMaterial> mat,
                                                  irr::video::IVideoDriver* driver);

/// Align an Irrlicht object to a the specified coordinate system.
MotionApiIrr void alignIrrlichtNode(irr::scene::ISceneNode* mnode, const MotionCoordsys<>& mcoords);

/// Draw contact points used by a MotionSystem in the current Irrlicht viewer.
/// The contact points are visually represented with short lines, of length mlen, aligned to contact normals.
MotionApiIrr int drawAllContactPoints(MotionVisualSystemIrrlicht* vis,
                                  double mlen = 1.0,
                                  ContactsDrawMode drawtype = ContactsDrawMode::CONTACT_NORMALS);

/// Draw contact informations as labels at the contact point.
MotionApiIrr int drawAllContactLabels(MotionVisualSystemIrrlicht* vis,
                                  ContactsLabelMode labeltype = ContactsLabelMode::CONTACT_FORCES_N_VAL,
                                  MotionColor col = MotionColor(1, 1, 1));

/// Draw reaction forces in all contacts in current Irrlicht viewer.
MotionApiIrr int drawAllLinks(MotionVisualSystemIrrlicht* vis,
                          double mlen = 1.0,
                          LinkDrawMode drawtype = LinkDrawMode::LINK_REACT_FORCE);

/// Draw contact informations as labels at the contact point.
MotionApiIrr int drawAllLinkLabels(MotionVisualSystemIrrlicht* vis,
                               LinkLabelMode labeltype = LinkLabelMode::LINK_REACT_FORCE_X,
                               MotionColor col = MotionColor(1, 1, 1));

/// Draw collision objects bounding boxes for rigid bodies (if they have a collision shape).
MotionApiIrr int drawAllBoundingBoxes(MotionVisualSystemIrrlicht* vis);

/// Draw coordinate systems of MotionBody objects.
MotionApiIrr int drawAllCOGs(MotionVisualSystemIrrlicht* vis, double scale = 0.01);

/// Draw coordinate systems of link frames.
MotionApiIrr int drawAllLinkframes(MotionVisualSystemIrrlicht* vis, double scale = 0.01);

MotionApiIrr void drawHUDviolation(MotionVisualSystemIrrlicht* vis,
                               int mx = 10,
                               int my = 290,
                               int sx = 300,
                               int sy = 100,
                               double spfact = 100.0);

MotionApiIrr void drawMotionFunction(MotionVisualSystemIrrlicht* vis,
                             std::shared_ptr<MotionFunction> fx,
                             double xmin = 0,
                             double xmax = 1,
                             double ymin = -1,
                             double ymax = 1,
                             int mx = 10,
                             int my = 290,
                             int sx = 300,
                             int sy = 100,
                             MotionColor col = MotionColor(1, 0, 0),
                             const char* title = 0);

/// Draw line segments in 3D space with given color.
MotionApiIrr void drawSegment(MotionVisualSystemIrrlicht* vis,
                          MotionVector<> start,
                          MotionVector<> end,
                          MotionColor col = MotionColor(1, 1, 1),
                          bool use_Zbuffer = false);

/// Draw a polyline in 3D space, given the array of points.
MotionApiIrr void drawPolyline(MotionVisualSystemIrrlicht* vis,
                           std::vector<MotionVector<> >& points,
                           MotionColor col = MotionColor(1, 1, 1),
                           bool use_Zbuffer = false);

/// Draw a circle line in 3D space with given color.
/// The circle is centered in the X-Y plane of the provided coordinate system.
MotionApiIrr void drawCircle(MotionVisualSystemIrrlicht* vis,
                         double radius,
                         MotionCoordsys<> pos = CSYSNORM,
                         MotionColor col = MotionColor(1, 1, 1),
                         int resolution = 36,
                         bool use_Zbuffer = false);

/// Draw a spring in 3D space with given color.
/// Specify the radius, the end points in absolute space, the resolution (i.e. the number of segments approximating the
/// helix) and the number of turns.
MotionApiIrr void drawSpring(MotionVisualSystemIrrlicht* vis,
                         double radius,
                         MotionVector<> start,
                         MotionVector<> end,
                         MotionColor col = MotionColor(1, 1, 1),
                         int resolution = 65,
                         double turns = 5,
                         bool use_Zbuffer = false);

MotionApiIrr void drawRotSpring(MotionVisualSystemIrrlicht* vis,
                            MotionCoordsys<> pos,
                            double radius,
                            double start_angle,
                            double end_angle,
                            MotionColor col = MotionColor(1, 1, 1),
                            int resolution = 65,
                            bool use_Zbuffer = false);

/// Draw grids in 3D space with given orientation, color, and spacing.
MotionApiIrr void drawGrid(MotionVisualSystemIrrlicht* vis,
                       double ustep = 0.1,
                       double vstep = 0.1,
                       int nu = 20,
                       int nv = 20,
                       MotionCoordsys<> pos = CSYSNORM,
                       MotionColor col = MotionColor(0.7f, 0.7f, 0.7f),
                       bool use_Zbuffer = false);

/// Draw color bar with a color map and 2D legend.
MotionApiIrr void drawColorbar(MotionVisualSystemIrrlicht* vis,
                           double vmin,
                           double vmax,
                           const std::string& label,
                           int mx = 740,
                           int my = 20,
                           int sx = 30,
                           int sy = 300);

MotionApiIrr void drawPlot3D(MotionVisualSystemIrrlicht* vis,
                         MotionMatrixConstRef X,  // x of points, in local csys x
                         MotionMatrixConstRef Y,  // y of points, in local csys y
                         MotionMatrixConstRef Z,  // z height map of points, in local csys z
                         MotionCoordsys<> pos = CSYSNORM,
                         MotionColor col = MotionColor(1, 1, 1),
                         bool use_Zbuffer = false);

/// Render run-time profiler info.
MotionApiIrr void drawProfiler(MotionVisualSystemIrrlicht* vis);

/// Draw RGB coordinate system.
MotionApiIrr void drawCoordsys(MotionVisualSystemIrrlicht* vis, const MotionCoordsys<>& coord = CSYSNORM, double scale = 1);

}  // end namespace tools

/// @} irrlicht_module

}  // end namespace irrlicht
}  // end namespace motion

#endif
