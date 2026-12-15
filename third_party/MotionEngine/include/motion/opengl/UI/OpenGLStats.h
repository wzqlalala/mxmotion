#ifndef MOTION_OPENGLHUD_H
#define MOTION_OPENGLHUD_H

#include "motion/opengl/core/OpenGLBase.h"
#include "motion/opengl/core/OpenGLMaterial.h"
#include "motion/opengl/shapes/OpenGLText.h"
#include "motion/opengl/OpenGLCamera.h"
#include "motion/opengl/shapes/OpenGLBars.h"

#include "motion/physics/System.h"

namespace motion {
namespace opengl {

/// @addtogroup opengl_module
/// @{

/// 基类 for an OpenGL stats overlay
class MOTION_OPENGL_API MotionOpenGLStats : public MotionOpenGLBase {
  public:
    virtual ~MotionOpenGLStats() {}

    virtual bool Initialize(MotionOpenGLCamera* camera);

    virtual void GenerateStats(MotionSystem& sys) = 0;
    virtual void GenerateHelp() {}

    virtual void Render();

    virtual void TakeDown() override;

  protected:
    /// Screen coordinates for text placement
    struct Screen {
        float LEFT;
        float TOP;
        float BOTTOM;
        float RIGHT;
        float CENTER;
        float SPACING;
        float SCALE;
        float SX;
        float SY;
    } screen;

    MotionOpenGLStats();

    double time_geometry, time_text, time_total, fps;

    MotionOpenGLText text;
    MotionOpenGLBars bars;
    MotionOpenGLShader font_shader;
    MotionOpenGLShader bar_shader;

    MotionOpenGLCamera* render_camera;

  private:
    void Update(const glm::ivec2& window_size,
                const double& dpi,
                const double& frame_per_sec,
                const double& t_geometry,
                const double& t_text,
                const double& t_total);

    friend class MotionOpenGLViewer;
};

/// Class that renders the text and other UI elements.
class MOTION_OPENGL_API MotionOpenGLStatsDefault : public MotionOpenGLStats {
  public:
    MotionOpenGLStatsDefault();
    virtual bool Initialize(MotionOpenGLCamera* camera) override;
    virtual void GenerateStats(MotionSystem& sys) override;
    virtual void GenerateHelp() override;

  private:
    void GenerateCamera();
    void GenerateSystem(MotionSystem& sys);
    void GenerateSolver(MotionSystem& sys);
    void GenerateCD(MotionSystem& sys);
    void GenerateRenderer();

    char buffer[50];
};

/// @} opengl_module

}  // namespace opengl
}  // namespace motion

#endif
