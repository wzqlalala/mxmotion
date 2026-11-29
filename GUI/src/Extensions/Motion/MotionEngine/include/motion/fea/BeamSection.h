#ifndef MOTION_BEAMSECTION_H
#define MOTION_BEAMSECTION_H

#include "motion/core/Mathematics.h"
#include "motion/core/Vector.h"
#include "motion/fea/BeamSectionShape.h"

namespace motion {
namespace fea {

/// @addtogroup fea_utils
/// @{

/// 基类 for internal variables of materials.
/// Especially useful for plasticity, where internal variables are used
/// to carry information on plastic flow, accumulated flow, etc.
class MotionApi MotionBeamMaterialInternalData {
  public:
    MotionBeamMaterialInternalData() : p_strain_acc(0) {}

    virtual ~MotionBeamMaterialInternalData(){};

    virtual void Copy(const MotionBeamMaterialInternalData& other) { p_strain_acc = other.p_strain_acc; }

    double p_strain_acc;  // accumulated flow,  \overbar\eps^p  in Neto-Owen book
};

/// 基类 for properties of beam sections.
/// A beam section can be shared between multiple beams.
/// A beam section contains the models for elasticity, plasticity, damping, etc.
class MotionApi MotionBeamSection {
  public:
    MotionBeamSection() {
        // default 可视化 as 1cm square tube
        this->draw_shape = motion_types::make_shared<MotionBeamSectionShapeRectangular>(0.01, 0.01);
    }

    virtual ~MotionBeamSection() {}

    /// 设置 graphical representation for this section. Might be used for collision too.
    /// This is a 2D profile used for 3D tesselation and 可视化 of the beam, but NOT used for physical
    /// properties, that you should rather define with other components of more specialized MotionBeamSection,
    /// such as for example adding MotionBeamSectionCosseratElasticity to a MotionBeamSectionCosserat, etc.
    void SetDrawShape(std::shared_ptr<MotionBeamSectionShape> mshape) { this->draw_shape = mshape; }

    /// Get the drawing shape of this section (i.e.a 2D profile used for drawing 3D tesselation and 可视化)
    /// By default a thin square section, use SetDrawShape() to change it.
    std::shared_ptr<MotionBeamSectionShape> GetDrawShape() const { return this->draw_shape; }

    /// Shortcut: adds a MotionBeamSectionShapeRectangular for 可视化 as a centered rectangular beam,
    /// and sets its width/height.
    /// NOTE: only for 可视化 - these thickness values do NOT have any meaning at a physical level, that is set
    /// in other ways.
    void SetDrawThickness(double thickness_y, double thickness_z) {
        this->draw_shape = motion_types::make_shared<MotionBeamSectionShapeRectangular>(thickness_y, thickness_z);
    }

    /// Shortcut: adds a MotionBeamSectionShapeCircular for 可视化 as a centered circular beam,
    /// and sets its radius.
    /// NOTE: only for 可视化 - this radius do NOT have any meaning at a physical level, that is set in other
    /// ways.
    void SetDrawCircularRadius(double draw_rad) {
        this->draw_shape = motion_types::make_shared<MotionBeamSectionShapeCircular>(draw_rad);
    }

    ///***OBSOLETE*** only for backward compability
    void SetCircular(bool ic) {}

  private:
    std::shared_ptr<MotionBeamSectionShape> draw_shape;
};

/// @} fea_utils

}  // end namespace fea
}  // end namespace motion

#endif
