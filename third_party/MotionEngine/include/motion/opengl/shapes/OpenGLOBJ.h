#ifndef MOTION_OPENGLOBJ_H
#define MOTION_OPENGLOBJ_H

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/shapes/OpenGLMesh.h"
#include "motion/opengl/shapes/obj/OpenGLOBJLoader.h"
#include "motion/opengl/core/OpenGLMaterial.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// 类： rendering an object.
class MOTION_OPENGL_API MotionOpenGLOBJ : public MotionOpenGLBase {
  public:
    MotionOpenGLOBJ();
    virtual ~MotionOpenGLOBJ();
    bool Initialize(std::string filename, MotionOpenGLMaterial mat, MotionOpenGLShader* shader);
    bool InitializeString(const char* mesh_data, MotionOpenGLMaterial mat, MotionOpenGLShader* shader);
    void Update(std::vector<glm::mat4>& model);
    virtual void Draw(const glm::mat4& projection, const glm::mat4& modelview);
    virtual void TakeDown();

  protected:
    std::vector<std::vector<glm::vec3> > vertices;
    std::vector<std::vector<glm::vec3> > normals;
    std::vector<std::vector<glm::vec2> > texcoords;
    std::vector<std::vector<GLuint> > indices;
    std::vector<std::string> names;
    std::vector<MotionOpenGLMesh> meshes;
    MotionOpenGLOBJLoader loader;
};

/// @} opengl_module

}
}

#endif
