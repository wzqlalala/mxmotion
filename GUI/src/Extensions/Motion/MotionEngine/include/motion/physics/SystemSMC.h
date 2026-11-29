#ifndef MOTION_SYSTEM_SMC_H
#define MOTION_SYSTEM_SMC_H

#include <algorithm>

#include "motion/physics/System.h"

namespace motion {

/// Class for a 物理系统 in which contact is modeled using a smooth (penalty-based) method.
class MotionApi MotionSystemSMC : public MotionSystem {
  public:
    /// Enum for SMC contact type.
    enum ContactForceModel {
        Hooke,         ///< linear Hookean model
        Hertz,         ///< nonlinear Hertzian model
        PlainCoulomb,  ///< basic tangential force definition for non-granular bodies
        Flores         ///< nonlinear Hertzian model
    };

    /// Enum for adhesion force model.
    enum AdhesionForceModel {
        Constant,  ///< constant adhesion force
        DMT,       ///< Derjagin-Muller-Toropov model
        Perko      ///< Perko et al. (2001) model
    };

    /// Enum for tangential displacement model.
    enum TangentialDisplacementModel {
        None,      ///< no tangential force
        OneStep,   ///< use only current relative tangential velocity
        MultiStep  ///< use contact history (from contact initiation)
    };

    /// 构造函数 for MotionSystemSMC.
    MotionSystemSMC(bool use_material_properties = true);

    /// 拷贝构造函数
    MotionSystemSMC(const MotionSystemSMC& other);

    virtual ~MotionSystemSMC() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionSystemSMC* Clone() const override { return new MotionSystemSMC(*this); }

    /// 返回 contact method supported by this system.
    virtual MotionContactMethod GetContactMethod() const override { return MotionContactMethod::SMC; }

    /// Replace the 接触容器.
    /// The provided container object must be inherited from MotionContactContainerSMC.
    virtual void SetContactContainer(std::shared_ptr<MotionContactContainer> container) override;

    /// Enable/disable using physical contact material properties.
    /// If true, contact coefficients are estimated from physical material properties.
    /// 其他wise, explicit values of stiffness and damping coefficients are used.
    void UseMaterialProperties(bool val) { m_use_mat_props = val; }
    /// Return true if contact coefficients are estimated from physical material properties.
    bool UsingMaterialProperties() const { return m_use_mat_props; }

    /// Set the normal 接触力 model.
    void SetContactForceModel(ContactForceModel model) { m_contact_model = model; }
    /// Get the current normal 接触力 model.
    ContactForceModel GetContactForceModel() const { return m_contact_model; }

    /// 设置 adhesion force model.
    void SetAdhesionForceModel(AdhesionForceModel model) { m_adhesion_model = model; }
    /// 获取 current adhesion force model.
    AdhesionForceModel GetAdhesionForceModel() const { return m_adhesion_model; }

    /// 设置 tangential displacement model.
    /// Note that currently MultiStep falls back to OneStep.
    void SetTangentialDisplacementModel(TangentialDisplacementModel model) { m_tdispl_model = model; }
    /// 获取 current tangential displacement model.
    TangentialDisplacementModel GetTangentialDisplacementModel() const { return m_tdispl_model; }

    /// Declare the 接触力s as stiff.
    /// If true, this enables calculation of 接触力 Jacobians.
    void SetStiffContact(bool val) { m_stiff_contact = val; }
    bool GetStiffContact() const { return m_stiff_contact; }

    /// Legacy zero-force penetration deadband, in model length units.
    /// Legacy contact force uses max(0, delta - deadband); this is not a
    /// penetration cap or IMPACT's damping full-depth parameter. IMPACT ignores
    /// this legacy setting. Zero (default) retains force at every positive overlap.
    void SetContactPenetrationDeadband(double d) { m_contact_penetration_deadband = std::max(0.0, d); }
    double GetContactPenetrationDeadband() const { return m_contact_penetration_deadband; }

    /// Slip velocity threshold.
    /// No tangential 接触力s are generated if the magnitude of the tangential
    /// relative velocity is below this value.
    void SetSlipVelocityThreshold(double vel);
    double GetSlipVelocityThreshold() const { return m_minSlipVelocity; }

    /// Characteristic impact velocity (Hooke 接触力 model).
    void SetCharacteristicImpactVelocity(double vel) { m_characteristicVelocity = vel; }
    double GetCharacteristicImpactVelocity() const { return m_characteristicVelocity; }

    /// 基类 for 接触力 calculation.
    /// A user can override thie default implementation by attaching a custom derived class; see
    /// SetContactForceAlgorithm.
    class MotionApi MotionContactForceSMC {
      public:
        virtual ~MotionContactForceSMC() {}

        /// Calculate 接触力 (resultant of both normal and tangential components) for a contact between two
        /// objects, obj1 and obj2. Note that this function is always called with delta > 0.
        virtual MotionVector<> CalculateForce(
            const MotionSystemSMC& sys,             ///< containing system
            const MotionVector<>& normal_dir,       ///< normal contact direction (expressed in global frame)
            const MotionVector<>& p1,               ///< most penetrated point on obj1 (expressed in global frame)
            const MotionVector<>& p2,               ///< most penetrated point on obj2 (expressed in global frame)
            const MotionVector<>& vel1,             ///< velocity of contact point on obj1 (expressed in global frame)
            const MotionVector<>& vel2,             ///< velocity of contact point on obj2 (expressed in global frame)
            const MotionMaterialCompositeSMC& mat,  ///< composite material for contact pair
            double delta,                       ///< overlap in normal direction
            double eff_radius,                  ///< effective radius of curvature at contact
            double mass1,                       ///< mass of obj1
            double mass2                        ///< mass of obj2
            ) const = 0;
    };

    /// Change the default SMC 接触力 calculation.
    virtual void SetContactForceAlgorithm(std::unique_ptr<MotionContactForceSMC>&& algorithm);

    /// Accessor for the current SMC 接触力 calculation.
    const MotionContactForceSMC& GetContactForceAlgorithm() const { return *m_force_algo; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    bool m_use_mat_props;                        ///< ���Ϊ�棬���mat�л�ȡ�Ӵ�����
    ContactForceModel m_contact_model;           ///< �Ӵ�ģ��
    AdhesionForceModel m_adhesion_model;         ///< �ھ���ģ��
    TangentialDisplacementModel m_tdispl_model;  ///< ����λ��ģ��
    bool m_stiff_contact;                        ///< ��ʾ���ԽӴ��ı��
    double m_minSlipVelocity;                    ///< ���ڴ˻����ٶȲ������������
    double m_characteristicVelocity;             ///< ��������ٶȣ�����ģ�ͣ�
    std::unique_ptr<MotionContactForceSMC> m_force_algo;
    double m_contact_penetration_deadband = 0.0; ///< legacy zero-force penetration deadband
};

MOTION_CLASS_VERSION(MotionSystemSMC, 0)

}  // end namespace motion

#endif
