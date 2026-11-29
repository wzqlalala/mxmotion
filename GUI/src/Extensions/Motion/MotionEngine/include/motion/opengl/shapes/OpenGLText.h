#ifndef MOTION_OPENGLTEXT_H
#define MOTION_OPENGLTEXT_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/core/OpenGLMaterial.h"

#include <map>

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Generic renderable text class that uses an atlas stored in the FontData.h file.
class MOTION_OPENGL_API MotionOpenGLText : public MotionOpenGLObject {
  public:
    MotionOpenGLText();
    bool Initialize(MotionOpenGLMaterial mat, MotionOpenGLShader* shader);

    virtual void Draw(const glm::mat4& projection = glm::mat4(1), const glm::mat4& view = glm::mat4(1)) override;
    virtual void TakeDown() override;

    void Update();
    void GenerateFontIndex();
    void Render(const std::string& str, float x, float y, float sx, float sy);

  private:
    typedef MotionOpenGLObject super;

    glm::vec4 color;
    GLuint color_handle, texture_handle;
    std::vector<glm::vec4> text_data;
    std::map<char, int> char_index;
    GLuint vbo, vao;

    GLuint texture, sampler;
};

/// @} opengl_module

}
}
#endif
