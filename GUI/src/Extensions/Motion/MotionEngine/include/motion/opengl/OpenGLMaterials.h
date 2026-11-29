#ifndef MOTION_OPENGLMATERIALS_H
#define MOTION_OPENGLMATERIALS_H

#include "motion/opengl/core/OpenGLMaterial.h"

namespace motion {
namespace opengl {

static glm::vec3 ColorConverter(int hex_value) {
    glm::vec3 rgbColor;

    rgbColor.r = ((hex_value >> 16) & 0xFF) / 255.0f;  // Extract the RR byte
    rgbColor.g = ((hex_value >> 8) & 0xFF) / 255.0f;   // Extract the GG byte
    rgbColor.b = ((hex_value)&0xFF) / 255.0f;          // Extract the BB byte

    return rgbColor;
}

/// @addtogroup opengl_module
/// @{

static MotionOpenGLMaterial white(glm::vec3(0, 0, 0), glm::vec3(1, 1, 1), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial red(glm::vec3(0, 0, 0), glm::vec3(1, 0, 0), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial cadet_blue(glm::vec3(0, 0, 0), glm::vec3(0.37, 0.62, 0.62), glm::vec3(1, 1, 1));

static MotionOpenGLMaterial grid(glm::vec3(0, 0, 0), ColorConverter(0x324D5C), glm::vec3(1, 1, 1));

static MotionOpenGLMaterial sphere_color(glm::vec3(0, 0, 0), ColorConverter(0xDE5B49), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial box_color(glm::vec3(0, 0, 0), ColorConverter(0xE37B40), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial cylinder_color(glm::vec3(0, 0, 0), ColorConverter(0xF0CA4D), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial cone_color(glm::vec3(0, 0, 0), ColorConverter(0x46B29D), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial mesh_color(glm::vec3(0, 0, 0), ColorConverter(0x3498DB), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial fea_color(glm::vec3(0, 0, 0), ColorConverter(0x00A388), glm::vec3(1, 1, 1));
static MotionOpenGLMaterial mpm_node_color(glm::vec3(0, 0, 0), ColorConverter(0xBEEB9F), glm::vec3(1, 1, 1));

static MotionOpenGLMaterial contact_color(glm::vec3(0, 0, 0), ColorConverter(0xFFF0A5), glm::vec3(1, 1, 1));

static MotionOpenGLMaterial text_mat(glm::vec3(0, 0, 0), glm::vec3(100.0f, 145.0f, 170.0f) / 255.0f, glm::vec3(1, 1, 1));

/// @} opengl_module

}
}

#endif
