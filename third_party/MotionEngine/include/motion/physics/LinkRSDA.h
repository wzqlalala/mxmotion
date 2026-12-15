#ifndef MOTION_LINK_RSDA_H
#define MOTION_LINK_RSDA_H

#include "motion/physics/Link.h"
#include "motion/physics/Body.h"
#include "motion/solver/KblockGeneric.h"
#include "motion/assets/PointPointShape.h"
#include <cmath>
#include <memory>

namespace motion {

/// 类： rotational spring-damper-actuator (RSDA) with the torque specified through a functor object.
/// By default, models a linear RSDA. The torque is applied in the current direction of the relative axis of rotation
/// (the Z axis of the joint reference frame). It is the user's responsibility to ensure that the kinematics of the
/// mechanism ensure that the two RSDA frames maintain their Z axes parallel.
/// The angle is measured positive from the X RSDA axis on the first body to the X RSDA axis on the second body.
class MotionApi MotionLinkRSDA : public MotionLink {
  public:
    MotionLinkRSDA();
    MotionLinkRSDA(const MotionLinkRSDA& other);
    ~MotionLinkRSDA();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkRSDA* Clone() const override { return new MotionLinkRSDA(*this); }

    /// Set spring coefficient (default: 0).
    /// Used only if no torque functor is provided (see RegisterTorqueFunctor).
    void SetSpringCoefficient(double k) { m_k = k; }
    double GetSpringCoefficient() const { return m_k; }

    /// Set damping coefficient (default: 0).
    /// Used only if no torque functor is provided (see RegisterTorqueFunctor).
    void SetDampingCoefficient(double r) { m_r = r; }

    /// Set constant actuation torque (default: 0).
    /// Used only if no torque functor is provided (see RegisterTorqueFunctor).
    void SetActuatorTorque(double t) { m_t = t; }

    /// 声明扭转弹簧/阻尼为刚性力元（开启后向线性求解器注入 12x12 隐式切线刚度与阻尼矩阵块 K/R）
    void IsStiff(bool val);
    bool IsStiff() const { return m_stiff; }

    /// 设置 RSDA rest angle (in radians).
    /// By default, this is calculated from the initial configuration.
    void SetRestAngle(double rest_angle);

    /// 设置 number of initial RSDA revolutions (default: 0).
    /// This number can be either positive or negative.
    void SetNumInitRevolutions(int n);

    /// 读取与恢复多圈角度追踪状态（供步级回滚自愈还原，避免被拒绝试算污染圈数）
    int GetNumRevolutions() const { return m_turns; }
    double GetLastAngle() const { return m_last_angle; }
    void RestoreAngleTracking(int turns, double last_angle) {
        m_turns = turns;
        m_last_angle = std::isfinite(last_angle) ? last_angle : 0.0;
    }

    /// 类： be used as a callback interface for calculating the general spring-damper torque.
    /// A derived class must implement the virtual operator().
    class MotionApi TorqueFunctor {
      public:
        virtual ~TorqueFunctor() {}

        /// Calculate and return the general spring-damper torque at the specified configuration.
        virtual double evaluate(double time,            ///< current time
                                double angle,           ///< relative angle of rotation
                                double vel,             ///< relative angular speed
                                const MotionLinkRSDA& link  ///< associated RSDA link
                                ) = 0;
    };

    /// Specify the callback object for calculating the torque.
    void RegisterTorqueFunctor(std::shared_ptr<TorqueFunctor> functor) { m_torque_fun = functor; }
    bool HasTorqueFunctor() const { return static_cast<bool>(m_torque_fun); }

    /// 获取 spring rest (free) angle.
    double GetRestAngle() const;

    /// Get current angle.
    double GetAngle() const;

    /// Get current deformation.
    double GetDeformation() const;

    /// Get current angle rate of change.
    double GetVelocity() const;

    /// Get current torque (in the direction of the torque element).
    double GetTorque() const;

    /// 获取 link coordinate system, expressed relative to Body2.
    /// This represents the 'main' reference of the link: reaction torques are expressed in this coordinate system.
    virtual MotionCoordsys<> GetLinkRelativeCoords() override;

    /// 获取 reference frame (expressed in and relative to the absolute frame) of the visual model.
    /// 返回 coordinate system on body1.
    virtual MotionFrame<> GetVisualModelFrame(unsigned int nclone = 0) override;

    /// Initialize the rotational spring by specifying the two bodies to be connected and an RSDA frame specified in the
    /// absolute frame. The RSDA is constructed such that it acts on the Z axis of the joint frame. Unless
    /// SetRestAngle() is explicitly called, the RSDA rest angle is set to 0.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first body frame
                    std::shared_ptr<MotionBody> body2,  ///< second body frame
                    const MotionCoordsys<>& csys        ///< RSDA frame orientation (in absolute frame)
    );

    /// Initialize the rotational spring by specifying the two bodies to be connected and RSDA frames on each body.
    /// If local = true, it is assumed that these quantities are specified in the local body frames. Otherwise, it is
    /// assumed that they are specified in the absolute frame. The RSDA is constructed such that it acts on the (assumed
    /// common) Z axis of the joint frames. Unless SetRestAngle() is explicitly called, the RSDA rest angle is
    /// calculated from the initial configuration.
    void Initialize(std::shared_ptr<MotionBody> body1,  ///< first body frame
                    std::shared_ptr<MotionBody> body2,  ///< second body frame
                    bool local,                     ///< true if data given in body local frames
                    const MotionCoordsys<>& csys1,      ///< RSDA frame orientation on body 1
                    const MotionCoordsys<>& csys2       ///< RSDA frame orientation on body 2
    );

    // 初始化后绑定端部 marker，并保留安装坐标系相对于 marker 的偏置。
    void SetMarkers(const std::shared_ptr<MotionMarker>& marker1,
                    const std::shared_ptr<MotionMarker>& marker2);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    struct SpringJacobians;

    virtual void Update(double time, bool update_assets = true) override;
    virtual void InjectKRMmatrices(MotionSystemDescriptor& descriptor) override;
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void ConstraintsFbLoadForces(double factor = 1) override;

    void CalcAngle();
    void AdjustAngle();
    void CreateJacobianMatrices();
    void ComputeQ(double time,
                  const MotionState& state_x,
                  const MotionStateDelta& state_w,
                  const MotionVector<>& modal_wvel1,
                  const MotionVector<>& modal_wvel2,
                  MotionVectorDynamic<>& Qforce) const;
    void ComputeJacobians(double time,
                          const MotionState& state_x,
                          const MotionStateDelta& state_w,
                          const MotionVector<>& modal_wvel1,
                          const MotionVector<>& modal_wvel2);

    std::weak_ptr<MotionMarker> m_marker1;
    std::weak_ptr<MotionMarker> m_marker2;
    MotionCoordsys<> m_frame_in_marker1;
    MotionCoordsys<> m_frame_in_marker2;

    // Joint frame orientations (in body local frames)
    MotionCoordsys<> m_csys1;  ///< joint frame orientation on body 1
    MotionCoordsys<> m_csys2;  ///< joint frame orientation on body 2

    MotionVector<> m_axis;  ///< RSDA axis (expressed in absolute frame)

    double m_k;  ///< spring coefficient (if no torque functor provided)
    double m_r;  ///< damping coefficient (if no torque functor provided)
    double m_t;  ///< constant actuation (if no torque functor provided)

    std::shared_ptr<TorqueFunctor> m_torque_fun;  ///< functor for torque calculation

    int m_turns;             ///< number of revolutions
    bool m_auto_rest_angle;  ///< if true, rest angle set at initialization
    double m_rest_angle;     ///< undeformed length
    double m_last_angle;     ///< angle at previuous evaluation
    double m_angle;          ///< current angle
    double m_angle_dt;       ///< current angle rate of change
    double m_torque;         ///< resulting torque along relative axis of rotation
    bool m_stiff = false;    ///< if true, assemble K/R tangent blocks
    std::unique_ptr<SpringJacobians> m_jacobians;

    friend class MotionRotSpringShape;
};

MOTION_CLASS_VERSION(MotionLinkRSDA, 0)

}  // end namespace motion

#endif
