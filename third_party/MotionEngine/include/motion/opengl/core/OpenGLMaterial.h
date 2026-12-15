#ifndef MOTION_OPENGLMATERIAL_H
#define MOTION_OPENGLMATERIAL_H

#include "motion/opengl/core/OpenGLBase.h"
#include <glm/glm.hpp>
namespace motion {
namespace opengl {

class MotionOpenGLMaterial : public MotionOpenGLBase {
 public:
  // constructor accepts 4 colors and sets them.
  MotionOpenGLMaterial(glm::vec3 a, glm::vec3 d, glm::vec3 s) {
    ambient_color = a;
    diffuse_color = d;
    specular_color = s;
  }
  // Dont need to take anything down so this function is empty
  void TakeDown() {}
  glm::vec3 ambient_color;
  glm::vec3 diffuse_color;
  glm::vec3 specular_color;
};
}
}
#endif  // END of CHOPENGLMATERIAL_H
