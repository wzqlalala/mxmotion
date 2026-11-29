#ifndef MOTION_OPENGLBARS_H
#define MOTION_OPENGLBARS_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/core/OpenGLMaterial.h"
#include "motion/opengl/core/OpenGLVertexAttributes.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Renders rectangular bars.
class MOTION_OPENGL_API MotionOpenGLBars : public MotionOpenGLObject {
  public:
    MotionOpenGLBars();
    bool Initialize(MotionOpenGLShader* _shader);
    
    virtual void Draw(const glm::mat4& projection = glm::mat4(1), const glm::mat4& view = glm::mat4(1)) override;
    virtual void TakeDown() override;
    
    bool PostInitialize();
    void AddBar(double left, double right, double top, double bottom, glm::vec3 color);
    void Update();
    void Clear();

  private:
    typedef MotionOpenGLObject super;

    std::vector<MotionOpenGLVertexAttributesPCN> data;
};

/// @} opengl_module

}
}

#endif
