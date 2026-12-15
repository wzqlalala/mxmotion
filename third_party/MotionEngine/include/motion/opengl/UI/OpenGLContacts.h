#ifndef MOTION_OPENGLCONTACTS_H
#define MOTION_OPENGLCONTACTS_H

#include "motion/opengl/core/OpenGLBase.h"
#include "motion/opengl/shapes/OpenGLCloud.h"

#include "motion/physics/System.h"

namespace motion {
class MotionSystemMulticore;
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Renders contact points as a point cloud
class MOTION_OPENGL_API MotionOpenGLContacts : public MotionOpenGLBase {
  public:
    MotionOpenGLContacts();
    bool Initialize(MotionOpenGLMaterial mat, MotionOpenGLShader* shader);
    void Draw(const glm::mat4& projection, const glm::mat4& view);
    void TakeDown();
    void Update(MotionSystem* physics_system);
    void SetPointSize(const float& pointsize) { contacts.SetPointSize(pointsize); }

  private:
    void UpdateChrono(MotionSystem* physics_system);
    void UpdateChronoMulticore(MotionSystemMulticore* system);

    MotionOpenGLCloud contacts;
    std::vector<glm::vec3> contact_data;
};

/// @} opengl_module

}
}

#endif
