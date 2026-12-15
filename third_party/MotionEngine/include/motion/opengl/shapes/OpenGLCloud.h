#ifndef MOTION_OPENGLCLOUD_H
#define MOTION_OPENGLCLOUD_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/core/OpenGLMaterial.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Generic renderable point cloud.
class MOTION_OPENGL_API MotionOpenGLCloud : public MotionOpenGLObject {
  public:
    MotionOpenGLCloud();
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
