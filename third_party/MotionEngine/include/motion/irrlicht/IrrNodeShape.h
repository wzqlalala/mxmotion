#ifndef MOTION_IRR_NODE_SHAPE_H
#define MOTION_IRR_NODE_SHAPE_H

#include <irrlicht.h>

#include "motion/assets/VisualShape.h"
#include "motion/assets/Glyphs.h"
#include "motion/assets/TriangleMeshShape.h"
#include "motion/assets/LineShape.h"
#include "motion/assets/PathShape.h"
#include "motion/assets/SurfaceShape.h"

#include "motion/irrlicht/ApiIrr.h"

#define ESNT_CHIRRNODE_SHAPE 1202

namespace motion {
namespace irrlicht {

/// @addtogroup irrlicht_module
/// @{

/// Irrlicht scene node associated with a visual shape in a visual model.
/// Such a node is a children of a MotionIrrNodeModel.
class MotionApiIrr MotionIrrNodeShape : public irr::scene::ISceneNode {
  public:
    MotionIrrNodeShape(std::shared_ptr<MotionVisualShape> shape,  ///< Motion 可视化 shape
                   irr::scene::ISceneNode* parent         ///< parent node in Irrlicht hierarchy
    );

    ~MotionIrrNodeShape() {}

    /// Get the associated 可视化 shape.
    std::shared_ptr<MotionVisualShape>& GetVisualShape() { return m_shape; }

    /// Update to reflect possible changes in the associated visual shape.
    void Update();

  private:
    void UpdateTriangleMesh(std::shared_ptr<MotionTriangleMeshShape> trianglemesh);
    void UpdateTriangleMesh_mat(std::shared_ptr<MotionTriangleMeshShape> trianglemesh);
    void UpdateTriangleMesh_col(std::shared_ptr<MotionTriangleMeshShape> trianglemesh);

    void UpdateTriangleMeshFixedConnectivity(std::shared_ptr<MotionTriangleMeshShape> trianglemesh);

    void UpdateGlyphs(std::shared_ptr<MotionGlyphs> glyphs);
    void UpdateSurface(std::shared_ptr<MotionSurfaceShape> surface);
    void UpdateLine(std::shared_ptr<geometry::MotionLine> line, unsigned int nvertexes);

    virtual irr::scene::ESCENE_NODE_TYPE getType() const override;
    virtual void render() override {}
    virtual const irr::core::aabbox3d<irr::f32>& getBoundingBox() const override { return m_box; }
    virtual ISceneNode* clone(ISceneNode* newParent, irr::scene::ISceneManager* newManager) override;

    irr::core::aabbox3d<irr::f32> m_box;     ///< bounding box
    std::shared_ptr<MotionVisualShape> m_shape;  ///< associated 可视化 shape
    bool m_initial_update;                   ///< flag forcing a first update
};

/// @} irrlicht_module

}  // namespace irrlicht
}  // end namespace motion

#endif
