#ifndef MOTION_OPENGLSHADER_H
#define MOTION_OPENGLSHADER_H

#include "motion/opengl/core/OpenGLBase.h"
#include <glm/glm.hpp>

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// Sample shader class that loads and compiles the vertex and fragment shaders.
class MOTION_OPENGL_API MotionOpenGLShader : public MotionOpenGLBase {
  public:
    MotionOpenGLShader();
    void TakeDown();
    void Use();
    bool CompileStrings(std::string shader_name, const char* vertex_shader, const char* fragment_shader);
    bool CompileFiles(std::string vertex_shader_file, std::string fragment_shader_file);
    void CompleteInit();

    virtual bool InitializeFiles(std::string vertex_shader_file, std::string fragment_shader_file);
    virtual bool InitializeStrings(std::string shader_name,
                                   const char* vertex_shader_file,
                                   const char* fragment_shader_file);
    virtual void CustomSetup();
    void CommonSetup(const GLfloat* projection, const GLfloat* view);
    void SetTime(const float& _time);
    void SetCamera(const glm::vec3& campos);
    void SetViewport(const glm::ivec2& viewport);
    GLuint GetUniformLocation(std::string name);
    GLuint view_matrix_handle;
    GLuint projection_matrix_handle;
    GLuint time_handle, camera_handle, viewport_size_handle;
    GLuint vertex_shader_id;
    GLuint fragment_shader_id;
    GLuint program_id;
    bool LoadShader(const std::string file_name, GLuint shader_id);
    bool LoadShaderString(const char* shader_string, GLuint shader_id);
    std::string GetShaderLog(GLuint shader_id);
    void CheckGlProgram(GLuint prog);
    float time;
    glm::vec3 camera_pos;
    glm::ivec2 viewport_size;
};

/// @} opengl_module

}
}

#endif
