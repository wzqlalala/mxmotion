#pragma once

#include "motion/core/Timer.h"

#include "motion/opengl/core/ApiOpenGL.h"
#include "motion/opengl/core/OpenGLBase.h"
#include "motion/opengl/OpenGLCamera.h"
#include "motion/opengl/core/OpenGLShader.h"
#include "motion/opengl/shapes/OpenGLCloud.h"
#include "motion/opengl/shapes/OpenGLWires.h"
#include "motion/opengl/shapes/OpenGLText.h"
#include "motion/opengl/shapes/OpenGLOBJ.h"
#include "motion/opengl/UI/OpenGLContacts.h"
#include "motion/opengl/UI/OpenGLStats.h"
#include "motion/opengl/UI/OpenGLGraphs.h"

#include <GLFW/glfw3.h>

namespace motion {
namespace opengl {

class MotionVisualSystemOpenGL;

/// @addtogroup opengl_module
/// @{

enum RenderMode { POINTS, WIREFRAME, SOLID };

/// OpenGL viewer, this class draws the system to the screen and handles input.
class MOTION_OPENGL_API MotionOpenGLViewer : public MotionOpenGLBase {
  public:
    MotionOpenGLViewer(MotionVisualSystemOpenGL* vis);
    ~MotionOpenGLViewer();
    bool Initialize();
    void TakeDown();
    void Render(bool render_stats);
    void DrawVisualModel(std::shared_ptr<MotionPhysicsItem> item);
    void RenderStats();
    void RenderContacts();
    void RenderAABB();
    void RenderGrid();
    void RenderFluid();
    void RenderParticles();
    void RenderFEA();
    void RenderPlots();
    void HandleInput(unsigned char key, int x, int y);

    MotionVisualSystemOpenGL* m_vis;

    glm::ivec2 window_size;
    glm::ivec2 window_position;
    glm::ivec2 window_physical_size;
    double dpi;
    float window_aspect;
    int interval;

    MotionOpenGLCamera render_camera;
    MotionOpenGLCamera ortho_camera;

    MotionOpenGLShader main_shader;
    MotionOpenGLShader cloud_shader;
    MotionOpenGLShader dot_shader;
    MotionOpenGLShader sphere_shader;

    MotionOpenGLOBJ sphere;
    MotionOpenGLOBJ box;
    MotionOpenGLOBJ cylinder;
    MotionOpenGLOBJ cone;

    MotionOpenGLCloud cloud;
    MotionOpenGLCloud fluid;
    MotionOpenGLWires grid;

    MotionOpenGLCloud particles;

    MotionOpenGLWires mpm_grid;
    MotionOpenGLCloud mpm_node;

    MotionOpenGLCloud fea_nodes;
    MotionOpenGLWires fea_elements;

    MotionOpenGLWires line_path;

    MotionOpenGLContacts contact_renderer;
    MotionOpenGLGraphs graph_renderer;

    std::vector<glm::vec3> cloud_data;
    std::vector<glm::vec3> fluid_data;
    std::vector<glm::vec3> fea_node_data;
    std::vector<glm::vec3> fea_element_data;
    std::vector<glm::vec3> grid_data;
    std::vector<glm::vec3> mpm_grid_data;
    std::vector<glm::vec3> mpm_node_data;
    std::vector<glm::vec3> line_path_data;
    std::vector<glm::vec3> particle_data;

    bool view_contacts, view_help, view_aabb, view_grid;
    bool use_vsync;
    RenderMode render_mode;

    RenderMode particle_render_mode;
    float particle_radius;

    MotionTimer<> timer_render;
    MotionTimer<> timer_text;
    MotionTimer<> timer_geometry;

    glm::mat4 model, view, projection, modelview;

    double old_time, current_time, time_total, time_text, time_geometry;
    double fps;

    std::vector<glm::mat4> model_box;
    std::vector<glm::mat4> model_sphere;
    std::vector<glm::mat4> model_cylinder;
    std::vector<glm::mat4> model_cone;
    std::map<std::string, MotionOpenGLMesh> obj_files;
    std::map<std::string, std::vector<glm::mat4> > model_obj;
};

/// @} opengl_module

}
}
