#ifndef MOTION_OPENGLWIRES_H
#define MOTION_OPENGLWIRES_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/core/OpenGLMaterial.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Renders a wireframe view for triangles.
class MOTION_OPENGL_API MotionOpenGLWires : public MotionOpenGLObject {
  public:
    MotionOpenGLWires();
    bool Initialize(const std::vector<glm::vec3>& data, MotionOpenGLMaterial mat, MotionOpenGLShader* shader);

    virtual void Draw(const glm::mat4& projection, const glm::mat4& view) override;
    virtual void TakeDown() override;
    
    void Update(const std::vector<glm::vec3>& data);
    void SetPointSize(const float& pointsize);

  private:
    typedef MotionOpenGLObject super;

    std::vector<glm::vec3> vertices;
    glm::vec4 color;
    float point_size;
    GLuint color_handle;
    GLuint point_size_handle;
};

/// @} opengl_module

}
}

#endif
