#ifndef MOTION_MATERIAL_SURFACE_H
#define MOTION_MATERIAL_SURFACE_H

#include <algorithm>

#include "motion/core/ClassFactory.h"
#include "motion/serialization/Archive.h"

namespace motion {

/// Enumeration of contact methods.
enum class MotionContactMethod {
    NSC,  ///< non-smooth, constraint-based (a.k.a. rigid-body) contact
    SMC   ///< smooth, penalty-based (a.k.a. soft-body) contact
};

/// 基类 for specifying material properties for 接触力 generation.
class MotionApi MotionMaterialSurface {
  public:
    virtual ~MotionMaterialSurface() {}

    /// "Virtual" copy constructor.
    virtual MotionMaterialSurface* Clone() const = 0;

    virtual MotionContactMethod GetContactMethod() const = 0;

    /// Static sliding friction coefficient.
    /// Usually in 0..1 range, rarely above. Default 0.6.
    void SetSfriction(float val) { static_friction = val; }
    float GetSfriction() const { return static_friction; }

    /// Kinetic sliding friction coefficient.
    void SetKfriction(float val) { sliding_friction = val; }
    float GetKfriction() const { return sliding_friction; }

    /// Set both static friction and kinetic friction at once, with same value.
    void SetFriction(float val);

    /// Rolling friction coefficient. Usually around 1E-3. Default 0.
    void SetRollingFriction(float val) { rolling_friction = val; }
    float GetRollingFriction() const { return rolling_friction; }

    /// Spinning friction coefficient. Usually around 1E-3. Default 0.
    void SetSpinningFriction(float val) { spinning_friction = val; }
    float GetSpinningFriction() const { return spinning_friction; }

    /// Normal coefficient of restitution. In the range [0,1]. Default 0.
    void SetRestitution(float val) { restitution = val; }
    float GetRestitution() const { return restitution; }

    virtual void ArchiveOUT(MotionArchiveOut& marchive);
    virtual void ArchiveIN(MotionArchiveIn& marchive);

    /// Construct and return a contact material of the specified type with default properties.
    static std::shared_ptr<MotionMaterialSurface> DefaultMaterial(MotionContactMethod contact_method);

    // Properties common to both NSC and SMC materials
    float static_friction;    ///< Static coefficient of friction
    float sliding_friction;   ///< Kinetic coefficient of friction
    float rolling_friction;   ///< Rolling coefficient of friction
    float spinning_friction;  ///< Spinning coefficient of friction
    float restitution;        ///< Coefficient of restitution

  protected:
    MotionMaterialSurface();
    MotionMaterialSurface(const MotionMaterialSurface& other);
};

MOTION_CLASS_VERSION(MotionMaterialSurface, 0)

/// Material information for a collision shape.
/// Provides mechanism for creating a contact material of type to a particular contact formulation (SMC or NSC).
class MotionApi MotionContactMaterialData {
  public:
    float mu;  ///< coefficient of friction
    float cr;  ///< coefficient of restitution
    float Y;   ///< Young's modulus
    float nu;  ///< Poisson ratio
    float kn;  ///< normal stiffness
    float gn;  ///< normal viscous damping
    float kt;  ///< tangential stiffness
    float gt;  ///< tangential viscous damping

    /// Define default properties for contact material information.
    MotionContactMaterialData();

    /// Define contact material data with provided properties.
    MotionContactMaterialData(float mu, float cr, float Y, float nu, float kn, float gn, float kt, float gt);

    /// Construct a contact material, consistent with the specified method, using the current data.
    std::shared_ptr<MotionMaterialSurface> CreateMaterial(MotionContactMethod contact_method) const;
};

/// 基类 for composite material for a contact pair.
class MotionApi MotionMaterialComposite {
  public:
    virtual ~MotionMaterialComposite() {}
};

/// 基类 for material composition strategy.
/// Implements the default combination laws for coefficients of friction, cohesion, compliance, etc.
/// 派生类es can override one or more of these combination laws.
/// Enabling the use of a customized composition strategy is system type-dependent.
class MotionApi MotionMaterialCompositionStrategy {
  public:
    virtual ~MotionMaterialCompositionStrategy() {}

    virtual float CombineFriction(float a1, float a2) const { return std::min<float>(a1, a2); }
    virtual float CombineCohesion(float a1, float a2) const { return std::min<float>(a1, a2); }
    virtual float CombineRestitution(float a1, float a2) const { return std::min<float>(a1, a2); }
    virtual float CombineDamping(float a1, float a2) const { return std::min<float>(a1, a2); }
    virtual float CombineCompliance(float a1, float a2) const { return a1 + a2; }

    virtual float CombineAdhesionMultiplier(float a1, float a2) const { return std::min<float>(a1, a2); }
    virtual float CombineStiffnessCoefficient(float a1, float a2) const { return (a1 + a2) / 2; }
    virtual float CombineDampingCoefficient(float a1, float a2) const { return (a1 + a2) / 2; }
};

}  // end namespace motion

#endif
