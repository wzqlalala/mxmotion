#ifndef MOTION_OPENGLMESH_H
#define MOTION_OPENGLMESH_H

/*	Based on code provided by: Perry Kivolowitz
 Draws a planar mesh
 Not super useful in itself but it can be wrapped into other shapes
 Also, texture coordinates are provided for texturing purposes
 */

#include "motion/opengl/core/OpenGLObject.h"
#include "motion/opengl/core/OpenGLVertexAttributes.h"
#include "motion/opengl/core/OpenGLMaterial.h"
#include "motion/assets/TriangleMeshShape.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Generic renderable triangle mesh.
class MOTION_OPENGL_API MotionOpenGLMesh : public MotionOpenGLObject {
  public:
    MotionOpenGLMesh();
    bool Initialize(std::vector<glm::vec3>& vertices,
                    std::vector<glm::vec3>& normals,
                    std::vector<glm::vec2>& texcoords,
                    std::vector<GLuint>& indices,
                    MotionOpenGLMaterial mat);
    bool Initialize(motion::MotionTriangleMeshShape* tri_mesh, MotionOpenGLMaterial mat);
    bool PostInitialize();
    void Update(std::vector<glm::mat4>& model);

    virtual void Draw(const glm::mat4& projection, const glm::mat4& view) override;
    virtual void TakeDown() override;

  protected:
    typedef MotionOpenGLObject super;

    std::vector<MotionOpenGLVertexAttributesPN> data;
    glm::vec3 ambient;
    glm::vec3 specular;
    glm::vec3 diffuse;
    int size;
};

/// @} opengl_module

}
}

#endif
