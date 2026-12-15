#ifndef MOTION_VISUAL_MODEL_H
#define MOTION_VISUAL_MODEL_H

#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Frame.h"
#include "motion/assets/VisualShape.h"
#include "motion/assets/VisualShapeFEA.h"

namespace motion {

// Forward declaration
class MotionPhysicsItem;

/// 基类 for a visual model which encapsulates a set of visual shapes.
/// Visual models can be instantiated and shared among different Motion physics items.
class MotionApi MotionVisualModel {
  public:
    /// A ShapeInstance is a pair of a (shared) shape and its position in the model.
    typedef std::pair<std::shared_ptr<MotionVisualShape>, MotionFrame<>> ShapeInstance;

    MotionVisualModel() {}
    ~MotionVisualModel() {}

    /// Add a visual shape with specified position within the model.
    void AddShape(std::shared_ptr<MotionVisualShape> shape,  ///< 可视化 shape
                  const MotionFrame<>& frame = MotionFrame<>()   ///< shape frame in model
    );

    /// Add visual shapes for an FEA mesh to this model.
    void AddShapeFEA(std::shared_ptr<MotionVisualShapeFEA> shapeFEA);

    /// 获取 number of visual shapes in the model.
    int GetNumShapes() const { return (int)m_shapes.size(); }

    /// 获取 visual shapes in the model.
    const std::vector<ShapeInstance>& GetShapes() const { return m_shapes; }

    /// 获取 specified visual shape in the model.
    std::shared_ptr<MotionVisualShape> GetShape(unsigned int i) const { return m_shapes[i].first; }

    /// 获取 number of visual shapes in the model.
    int GetNumShapesFEA() const { return (int)m_shapesFEA.size(); }

    /// Get the FEA 可视化 shapes in the model.
    const std::vector<std::shared_ptr<MotionVisualShapeFEA>>& GetShapesFEA() const { return m_shapesFEA; }

    /// Get the specified FEA 可视化 object in the model.
    std::shared_ptr<MotionVisualShapeFEA> GetShapeFEA(unsigned int i) const { return m_shapesFEA[i]; }

    /// 获取 coordinate frame of the specified visual shape in the model (relative to the model frame).
    const MotionFrame<>& GetShapeFrame(unsigned int i) const { return m_shapes[i].second; }

    /// Erase all shapes in this model.
    void Clear();

    /// Erase the specified visual shape from this model.
    void Erase(std::shared_ptr<MotionVisualShape> shape);

  private:
    /// Update this visual model with information for the owning physical object.
    /// Since a visual model can be shared in multiple instances, this function may be called with different owners.
    void Update(MotionPhysicsItem* owner, const MotionFrame<>& frame);

    std::vector<ShapeInstance> m_shapes;
    std::vector<std::shared_ptr<MotionVisualShapeFEA>> m_shapesFEA;

    friend class MotionVisualModelInstance;
};

/// A visual model instance encodes a potentially shared visual model and its owning physics item.
/// Multiple instances of a visual model can be associated with the same physics item or the same visual model can be
/// instanced in multiple physics items.
class MotionApi MotionVisualModelInstance {
  public:
    ~MotionVisualModelInstance() {}

    /// 获取 associated visual model.
    std::shared_ptr<MotionVisualModel> GetModel() const { return m_model; }

    /// Update this visual model with information for the owning physical object.
    void Update(const MotionFrame<>& frame);

  private:
    MotionVisualModelInstance(std::shared_ptr<MotionVisualModel> model);

    std::shared_ptr<MotionVisualModel> m_model;
    MotionPhysicsItem* m_owner;

    friend class MotionPhysicsItem;
};

}  // namespace motion

#endif
