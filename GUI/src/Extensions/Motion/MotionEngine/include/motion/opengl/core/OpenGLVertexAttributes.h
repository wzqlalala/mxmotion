#ifndef MOTION_OPENGLVERTEXATTRIBUTE_H
#define MOTION_OPENGLVERTEXATTRIBUTE_H

#include "motion/opengl/core/ApiOpenGL.h"
#include <glm/glm.hpp>

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Support for ADS lighting with glow and texture coordinates.
class MOTION_OPENGL_API MotionOpenGLVertexAttributesPADSNT {
  public:
    MotionOpenGLVertexAttributesPADSNT();
    MotionOpenGLVertexAttributesPADSNT(const glm::vec3& p,
                                   const glm::vec3& c_a,
                                   const glm::vec3& c_d,
                                   const glm::vec3& c_s,
                                   const glm::vec3& n,
                                   const glm::vec2& t);
    MotionOpenGLVertexAttributesPADSNT(const MotionOpenGLVertexAttributesPADSNT& other);
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color_ambient;
    glm::vec3 color_diffuse;
    glm::vec3 color_specular;
    glm::vec2 texture_coordinate;
};

/// Support for ADS lighting with glow.
class MOTION_OPENGL_API MotionOpenGLVertexAttributesPADSN {
  public:
    MotionOpenGLVertexAttributesPADSN();
    MotionOpenGLVertexAttributesPADSN(const glm::vec3& p,
                                  const glm::vec3& c_a,
                                  const glm::vec3& c_d,
                                  const glm::vec3& c_s,
                                  const glm::vec3& n);
    MotionOpenGLVertexAttributesPADSN(const MotionOpenGLVertexAttributesPADSN& other);
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color_ambient;
    glm::vec3 color_diffuse;
    glm::vec3 color_specular;
};

class MOTION_OPENGL_API MotionOpenGLVertexAttributesPCNT {
  public:
    MotionOpenGLVertexAttributesPCNT();
    MotionOpenGLVertexAttributesPCNT(const glm::vec3& p, const glm::vec3& c, const glm::vec3& n, const glm::vec2& t);
    MotionOpenGLVertexAttributesPCNT(const MotionOpenGLVertexAttributesPCNT& other);
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;
    glm::vec2 texture_coordinate;
};

class MOTION_OPENGL_API MotionOpenGLVertexAttributesPCN {
  public:
    MotionOpenGLVertexAttributesPCN();
    MotionOpenGLVertexAttributesPCN(const glm::vec3& p, const glm::vec3& c, const glm::vec3& n);
    MotionOpenGLVertexAttributesPCN(const MotionOpenGLVertexAttributesPCN& other);
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;
};

class MOTION_OPENGL_API MotionOpenGLVertexAttributesPN {
  public:
    MotionOpenGLVertexAttributesPN();
    MotionOpenGLVertexAttributesPN(const glm::vec3& p, const glm::vec3& n);
    MotionOpenGLVertexAttributesPN(const MotionOpenGLVertexAttributesPN& other);
    glm::vec3 position;
    glm::vec3 normal;
};

class MOTION_OPENGL_API MotionOpenGLVertexAttributesP {
  public:
    MotionOpenGLVertexAttributesP();
    MotionOpenGLVertexAttributesP(const glm::vec3& p);
    MotionOpenGLVertexAttributesP(const MotionOpenGLVertexAttributesP& other);
    glm::vec3 position;
};

/// @} opengl_module

}
}

#endif
