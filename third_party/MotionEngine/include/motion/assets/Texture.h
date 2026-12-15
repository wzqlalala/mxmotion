#ifndef MOTION_TEXTURE_H
#define MOTION_TEXTURE_H

#include <string>

#include "motion/core/ApiCE.h"
#include "motion/core/Vector2.h"

namespace motion {

/// 类： defining a texture.
/// Encapsulates the texture filename and texture scale.
class MotionApi MotionTexture {
  public:
    MotionTexture();
    MotionTexture(const char* filename);
    MotionTexture(const std::string& filename, float scale_x = 1, float scale_y = 1);

    ~MotionTexture() {}

    /// 获取 texture filename.
    const std::string& GetFilename() const { return m_filename; }

    /// 设置 texture filename.
    void SetFilename(const std::string& filename) { m_filename = filename; }

    /// 设置 texture scale (in X and Y directions).
    void SetScale(float sx, float sy);

    /// 设置 texture scale (in X and Y directions).
    void SetScale(const MotionVector2<float>& scale);

    /// 获取 texture scales (in X and Y directions)
    float GetScaleX() const { return m_scale.x(); }
    float GetScaleY() const { return m_scale.y(); }

    /// 获取 texture scales (in X and Y directions)
    const MotionVector2<float>& GetScale() const { return m_scale; }

    /// Method to allow serialization of transient data to archives.
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    void ArchiveIN(MotionArchiveIn& marchive);

  private:
    std::string m_filename;
    MotionVector2<float> m_scale;
};

MOTION_CLASS_VERSION(MotionTexture, 0)

}  // end namespace motion

#endif
