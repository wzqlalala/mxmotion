#ifndef MOTION_POINTPOINT_SHAPE_H
#define MOTION_POINTPOINT_SHAPE_H

#include "motion/assets/LineShape.h"

namespace motion {

/// 基类 for 可视化 of some deformable line shape
/// between two moving points related to the parent MotionPhysicsItem.
/// (at this point, only MotionLink and its derivatives are supported.)
/// NOTE: An instance of this class should not be shared among multiple MotionPhysicsItem instances.
/// Otherwise drawing may broken since each physics item will try to update
/// geometry of the line and causes race conditions.

class MotionApi MotionPointPointShape : public MotionLineShape {
  public:
    MotionPointPointShape() = default;

    // Call UpdateLineGeometry() if updater has any pair of points.
    // (at this point, only MotionLink and its derivatives are supported.)
    virtual void Update(MotionPhysicsItem* updater, const MotionFrame<>& coords) override;

  private:
    // Update underlying line geometry from given two endpoints.
    // This method will be called on Update() call and should be implemented by derived classes.
    virtual void UpdateLineGeometry(const MotionVector<>& endpoint1, const MotionVector<>& endpoint2) = 0;
};

/// Shape for visualizing a line segment between two moving points related to the parent MotionPhysicsItem.
/// - Currently, only MotionLink and its derivatives are supported.
/// - An instance of this class should not be shared among multiple MotionPhysicsItem instances. Otherwise drawing may
///   broken since each physics item will try to update geometry of the line and causes race conditions.
class MotionApi MotionSegmentShape : public MotionPointPointShape {
  private:
    // Set line geometry as segment between two end point
    virtual void UpdateLineGeometry(const MotionVector<>& endpoint1, const MotionVector<>& endpoint2) override;
};

/// Shape for visualizing a coil spring between two moving points related to the parent MotionPhysicsItem.
/// Notes:
/// - Currently, only MotionLink and its derivatives are supported.
/// - An instance of this class should not be shared among multiple MotionPhysicsItem instances. Otherwise drawing may
///   broken since each physics item will try to update geometry of the line and causes race conditions.
class MotionApi MotionSpringShape : public MotionPointPointShape {
  public:
    MotionSpringShape(double mradius = 0.05, int mresolution = 65, double mturns = 5.)
        : radius(mradius), turns(mturns), resolution(mresolution) {}
    double GetRadius() { return radius; }
    size_t GetResolution() { return resolution; }
    double GetTurns() { return turns; }

  private:
    // Set line geometry as coil between two end point
    virtual void UpdateLineGeometry(const MotionVector<>& endpoint1, const MotionVector<>& endpoint2) override;

  private:
    double radius;
    double turns;
    size_t resolution;
};

/// Shape representing a rotational spring.
class MotionApi MotionRotSpringShape : public MotionLineShape {
  public:
    MotionRotSpringShape(double radius, int resolution = 65) : m_radius(radius), m_resolution(resolution) {}

    virtual void Update(MotionPhysicsItem* updater, const MotionFrame<>& coords) override;

  private:
    double m_radius;
    size_t m_resolution;
};

}  // end namespace motion

#endif
