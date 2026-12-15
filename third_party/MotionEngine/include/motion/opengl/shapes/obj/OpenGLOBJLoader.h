#ifndef MOTION_OPENGLOBJLOADER_H
#define MOTION_OPENGLOBJLOADER_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/third_party/tinyobjloader/tiny_obj_loader.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Uses the tiny_obj_loader library to load an OBJ file in the proper format.
class MotionOpenGLOBJLoader : public MotionOpenGLBase {
  public:
    MotionOpenGLOBJLoader();
    void LoadObject(const char* mesh_file,
                    std::vector<std::vector<glm::vec3> >& vertices,
                    std::vector<std::vector<glm::vec3> >& normals,
                    std::vector<std::vector<glm::vec2> >& texcoords,
                    std::vector<std::vector<GLuint> >& indices,
                    std::vector<std::string>& names);
    void TakeDown() {}

  private:
};

/// @} opengl_module

}  // namespace opengl
}  // namespace motion

#endif
