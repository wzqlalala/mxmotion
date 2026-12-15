#ifndef MOTION_VISUAL_SHAPE_H
#define MOTION_VISUAL_SHAPE_H

#include "motion/core/Math.h"
#include "motion/core/Frame.h"

#include "motion/assets/Color.h"
#include "motion/assets/VisualMaterial.h"

namespace motion {

class MotionPhysicsItem;

/// 基类 for a 可视化 asset for rendering (run-time or post processing).
/// Encapsulates basic information about the shape position, materials, and visibility.
class MotionApi MotionVisualShape {
  public:
    virtual ~MotionVisualShape() {}

    /// Set this 可视化 asset as visible.
    void SetVisible(bool mv) { visible = mv; }

    /// Return true if the asset is set as visible.
    bool IsVisible() const { return visible; }

    /// 设置 diffuse color for this shape.
    /// This changes the color of the first material in the list of materials for this shape.
    /// If no materials are defined for a shape, one is first created by duplicating the default material.
    void SetColor(const MotionColor& col);

    /// 返回 diffuse color of the first material in the list of materials for this shape.
    /// If no materials are defined, return the color of the default material.
    MotionColor GetColor() const;

    /// Set opacity for this shape (0: fully transparent; 1: fully opaque).
    /// This changes the first material in the list of materials for this shape.
    /// If no materials are defined for a shape, one is first created by duplicating the default material.
    void SetOpacity(float val);

    /// Get opacity of the first material in the list of materials for this shape.
    /// If no materials are defined, return the color of the default material.
    float GetOpacity() const;

    /// 设置 diffuse texture map for this shape.
    /// This changes the texture of the first material in the list of materials for this shape.
    /// If no materials are defined for a shape, one is first created by duplicating the default material.
    void SetTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);

    /// 返回 diffuse texture map of the first material in the list of materials for this shape.
    /// If no materials are defined, return an empty string (no texture for the default material).
    std::string GetTexture() const;

    /// Set this 可视化 shape as modifiable (default: false for primitive shapes, true otherwise).
    /// Set to false to indicate that the asset never changes and therefore does not require updates
    /// (e.g. for a non-deformable triangular mesh). Note that this also includes changes in materials.
    /// A particular 可视化 system may take advantage of this setting to accelerate rendering.
    void SetMutable(bool val) { is_mutable = val; }

    /// Return true if the 可视化 shape is marked as modifiable.
    bool IsMutable() const { return is_mutable; }

    /// Add a 可视化 material and return its index in the list of materials.
    int AddMaterial(std::shared_ptr<MotionVisualMaterial> material);

    /// Replace the material with specified index.
    /// No-op if there is no material with given index.
    void SetMaterial(int i, std::shared_ptr<MotionVisualMaterial> material);

    /// Get the list of 可视化 materials.
    std::vector<std::shared_ptr<MotionVisualMaterial>>& GetMaterials() { return material_list; }

    /// 获取 specified material in the list.
    std::shared_ptr<MotionVisualMaterial> GetMaterial(int i) { return material_list[i]; }

    /// Get the number of 可视化 materials.
    int GetNumMaterials() const { return (int)material_list.size(); }

  protected:
    MotionVisualShape();

    /// Update this visual shape with information for the owning physical object.
    /// Since a visual shape can be shared in multiple instances, this function may be called with different updaters.
    virtual void Update(MotionPhysicsItem* updater, const MotionFrame<>& frame) {}

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

    bool visible;     ///< shape visibility flag
    bool is_mutable;  ///< flag indicating whether the shape is rigid or deformable

    std::vector<std::shared_ptr<MotionVisualMaterial>> material_list;  ///< list of 可视化 materials

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW

    friend class MotionVisualModel;
};

MOTION_CLASS_VERSION(MotionVisualShape, 0)

}  // end namespace motion

#endif
