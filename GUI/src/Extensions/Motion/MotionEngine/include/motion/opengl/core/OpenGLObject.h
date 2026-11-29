#ifndef MOTION_OPENGLOBJECT_H
#define MOTION_OPENGLOBJECT_H

#include "motion/opengl/core/OpenGLBase.h"
#include "motion/opengl/core/OpenGLShader.h"

#include <vector>

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// 基类 for all drawable objects.
class MOTION_OPENGL_API MotionOpenGLObject : public MotionOpenGLBase {
  public:
    MotionOpenGLObject();
    virtual ~MotionOpenGLObject();

    bool Initialize();
    bool PostGLInitialize(const GLvoid* ptr, GLsizeiptr size);
    void AttachShader(MotionOpenGLShader* new_shader);

    virtual void TakeDown() override;
    virtual void Draw(const glm::mat4& projection, const glm::mat4& modelview) = 0;

  protected:
    GLuint vertex_array_handle;
    GLuint vertex_data_handle;
    GLuint vertex_element_handle;
    GLuint vertex_ambient_handle;
    GLuint vertex_diffuse_handle;
    GLuint vertex_specular_handle;
    GLuint vertex_model_handle;
    std::vector<GLuint> vertex_indices;
    MotionOpenGLShader* shader;

  private:
    void InternalInitialize();
};

/// @} opengl_module

}
}

#endif
