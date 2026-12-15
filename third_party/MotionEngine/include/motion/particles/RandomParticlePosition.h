#ifndef MOTION_RANDOMPARTICLEPOSITION_H
#define MOTION_RANDOMPARTICLEPOSITION_H

#include <memory>

#include "motion/core/Mathematics.h"
#include "motion/core/Vector.h"
#include "motion/core/Matrix.h"
#include "motion/core/Distribution.h"
#include "motion/geometry/Surface.h"
#include "motion/geometry/Volume.h"

namespace motion {
namespace particlefactory {

/// BASE class for generators of random 粒子 positions.
/// By default it simply always returns Pxyz={0,0,0}, so it
/// it is up to sub-classes to implement more sophisticated randomizations.
class MotionRandomParticlePosition {
  public:
    MotionRandomParticlePosition() {}
    virtual ~MotionRandomParticlePosition() {}

    /// Function that creates a random position each
    /// time it is called.
    /// Note: it must be implemented by children classes!
    virtual MotionVector<> RandomPosition() { return VNULL; }
};

/// Class for generator of random 粒子 positions
/// scattered over a rectangle outlet in 3D space
class MotionRandomParticlePositionRectangleOutlet : public MotionRandomParticlePosition {
  public:
    MotionRandomParticlePositionRectangleOutlet() {
        // defaults
        outlet = CSYSNORM;
        width = 0.1;
        height = 0.1;
    }

    /// Function that creates a random position each
    /// time it is called.
    virtual MotionVector<> RandomPosition() override {
        MotionVector<> localp = MotionVector<>(MotionRandom() * width - 0.5 * width, MotionRandom() * height - 0.5 * height, 0);
        return outlet.TransformLocalToParent(localp);
    }
    /// Access the coordinate system of the rectangular outlet.
    /// The outlet width is on the X direction of this csys, and the
    /// outled height is on the Y direction of this csys.
    MotionCoordsys<>& Outlet() { return outlet; }

    /// Access the width of the rectangular outlet, that is on the X axis of the coordinate
    double& OutletWidth() { return width; }

    /// Access the height of the rectangular outlet, that is on the Y axis of the coordinate
    double& OutletHeight() { return height; }

  private:
    MotionCoordsys<> outlet;
    double width;
    double height;
};

/// Class for generator of random 粒子 positions
/// scattered over a parametric surface
class MotionRandomParticlePositionOnGeometry : public MotionRandomParticlePosition {
  public:
    MotionRandomParticlePositionOnGeometry() {
        m_geometry = motion_types::make_shared<geometry::MotionBox>(MotionVector<>(0.1, 0.1, 0.1));
    }

    /// Function that creates a random position each
    /// time it is called.
    virtual MotionVector<> RandomPosition() override {
        if (auto mline = std::dynamic_pointer_cast<geometry::MotionLine>(m_geometry)) {
            mline->Evaluate(m_frame.GetPos(), MotionRandom());
        }
        else if (auto msurface = std::dynamic_pointer_cast<geometry::MotionSurface>(m_geometry)) {
            msurface->Evaluate(m_frame.GetPos(), MotionRandom(), MotionRandom());
        }
        else if (auto mvolume = std::dynamic_pointer_cast<geometry::MotionVolume>(m_geometry)) {
            mvolume->Evaluate(m_frame.GetPos(), MotionRandom(), MotionRandom(), MotionRandom());
        }
        return m_frame.GetPos();
    }

    /// 设置 parametric surface used for this outlet.
    /// The surface will be sampled uniformly over its U,V parametric coordinates. In cas of lines, oly U is used, in
    /// case of parametric volumes, U,V,W.
    void SetGeometry(std::shared_ptr<geometry::MotionGeometry> geometry, const MotionFrame<>& frame) {
        m_geometry = geometry;
        m_frame = frame;
    }

  private:
    std::shared_ptr<geometry::MotionGeometry> m_geometry;
    MotionFrame<> m_frame;
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
