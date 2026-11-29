#ifndef MOTION_CAMERA_H
#define MOTION_CAMERA_H

#include "motion/core/Vector.h"

namespace motion {

// Forward declaration
class MotionPhysicsItem;

/// 类： defining a camera point of view with basic settings.
class MotionApi MotionCamera {
  public:
    MotionCamera();
    virtual ~MotionCamera() {}

    /// 设置 position of the observer (eye point).
    /// Expressed in the local coordinate system.
    void SetPosition(const MotionVector<>& pos) { position = pos; }
    /// 获取 position of the observer (eye point).
    /// Expressed in the local coordinate system.
    const MotionVector<>& GetPosition() const { return position; }

    /// 设置 position of the target point (aim point).
    /// Expressed in the local coordinate system.
    void SetAimPoint(const MotionVector<>& point) { aimpoint = point; }
    /// 获取 position of the target point (aim point).
    /// Expressed in the local coordinate system.
    const MotionVector<>& GetAimPoint() const { return aimpoint; }

    /// 设置 position of the 'up' direction of the camera (default is vertical, VECT_Y).
    /// Expressed in the local coordinate system.
    void SetUpVector(const MotionVector<>& up) { upvector = up.GetNormalized(); }
    /// 获取 position of the 'up' direction of the camera (default is vertical, VECT_Y).
    /// Expressed in the local coordinate system.
    const MotionVector<>& GetUpVector() const { return upvector; }

    /// 设置 opening angle of the lenses, in degrees, on horizontal direction.
    /// E.g., 60=wide angle, 30=tele, etc.
    void SetAngle(double deg) { angle = deg; }
    /// 获取 opening angle of the lenses, in degrees, on horizontal direction
    double GetAngle() const { return angle; }

    /// 设置 Field Of View, if the 可视化 supports focusing.
    void SetFOV(double f) { fov = f; }
    /// 获取 Field Of View, if the 可视化 supports focusing.
    double GetFOV() const { return fov; }

    /// 设置 Horizontal/Vertical size ratio. Default = 4/3.
    /// For instance, 4/3 can be used if rendering to 800x600 images with square pixels.
    void SetHVratio(double mf) { hvratio = mf; }
    /// 获取 Horizontal/Vertical size ratio. Default = 4/3.
    /// For instance, 4/3 can be used if rendering to 800x600 images with square pixels.
    double GetHVratio() const { return hvratio; }

    /// Set to 'true' if you want to disable perspective and get a 'flat' view.
    /// This must be supported by the 可视化 system. By default is 'false'.
    void SetOrthographic(bool mode) { isometric = mode; }
    /// If 'true' it means that perspective projection is disabled and you get a 'flat' view.
    /// This must be supported by the 可视化 system. By default is 'false'.
    bool IsOrthographic() const { return isometric; }

    /// Update the camera state.
    /// This function is automatically called by the owner physics item.
    virtual void Update() {}

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& archive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& archive);

  private:
    MotionVector<> position;
    MotionVector<> aimpoint;
    MotionVector<> upvector;
    double angle;
    double fov;
    double hvratio;
    bool isometric;

    MotionPhysicsItem* m_owner;

    friend class MotionPhysicsItem;
};

MOTION_CLASS_VERSION(MotionCamera, 0)

}  // end namespace motion

#endif
