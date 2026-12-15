#ifndef MOTION_OPENGLGRAPHS_H
#define MOTION_OPENGLGRAPHS_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/core/OpenGLMaterial.h"
#include "motion/opengl/shapes/OpenGLWires.h"

#include "motion/physics/System.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// 类：用于 render simple plots for the UI
class MOTION_OPENGL_API MotionOpenGLGraphs {
  public:
    MotionOpenGLGraphs();
    bool Initialize(MotionOpenGLMaterial mat, MotionOpenGLShader* _shader);
    void Draw(const glm::mat4& projection, const glm::mat4& modelview);
    void TakeDown();
    void Update(MotionSystem* physics_system, const glm::ivec2& window_size);

  private:
    std::vector<glm::vec3> plot_data;
    MotionOpenGLWires plots;
};

/// @} opengl_module

}
}

#endif
