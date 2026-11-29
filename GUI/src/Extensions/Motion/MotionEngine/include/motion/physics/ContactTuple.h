#ifndef MOTION_CONTACTTUPLE_H
#define MOTION_CONTACTTUPLE_H

#include "motion/core/Frame.h"
#include "motion/solver/ConstraintTwoTuplesContactN.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/collision/CollisionModel.h"
#include "motion/collision/CollisionInfo.h"

namespace motion {

class MotionContactContainer;

/// 基类 for contact between two generic MotionContactable objects.
/// T1 and T2 are of MotionContactable sub classes.

template <class Ta, class Tb>
class MotionContactTuple {
  public:
    typedef typename Ta::type_variable_tuple_carrier typecarr_a;
    typedef typename Tb::type_variable_tuple_carrier typecarr_b;

  protected:
    MotionContactContainer* container;  ///< associated 接触容器

    Ta* objA;  ///< first MotionContactable object in the pair
    Tb* objB;  ///< second MotionContactable object in the pair

    MotionVector<> p1;      ///< max penetration point on geo1, after refining, in abs space
    MotionVector<> p2;      ///< max penetration point on geo2, after refining, in abs space
    MotionVector<> normal;  ///< normal, on surface of master reference (geo1)

    MotionMatrix33<> contact_plane;  ///< the plane of contact (X is normal direction)

    double norm_dist;   ///< penetration distance (negative if going inside) after refining
    double eff_radius;  ///< effective radius of curvature at contact

  public:
    //
    // CONSTRUCTORS
    //

    MotionContactTuple() {}

    MotionContactTuple(MotionContactContainer* mcontainer,          ///< 接触容器
                   Ta* mobjA,                               ///< MotionContactable object A
                   Tb* mobjB,                               ///< MotionContactable object B
                   const collision::MotionCollisionInfo& cinfo  ///< data for the contact pair
    ) {
        assert(mcontainer);
        assert(mobjA);
        assert(mobjB);

        container = mcontainer;
    }

    virtual ~MotionContactTuple() {}

    //
    // 函数
    //

    /// Reinitialize geometric information for this contact for reuse.
    void Reset_cinfo(Ta* mobjA,                               ///< MotionContactable object A
                     Tb* mobjB,                               ///< MotionContactable object B
                     const collision::MotionCollisionInfo& cinfo  ///< data for the contact pair
    ) {
        assert(mobjA);
        assert(mobjB);

        this->objA = mobjA;
        this->objB = mobjB;

        this->p1 = cinfo.vpA;
        this->p2 = cinfo.vpB;
        this->normal = cinfo.vN;
        this->norm_dist = cinfo.distance;
        this->eff_radius = cinfo.eff_radius;

        // Contact plane
        MotionVector<> Vx, Vy, Vz;
        XdirToDxDyDz(normal, VECT_Y, Vx, Vy, Vz);
        contact_plane.Set_A_axis(Vx, Vy, Vz);
    }

    /// 获取 colliding object A, with point P1
    Ta* GetObjA() { return this->objA; }

    /// 获取 colliding object B, with point P2
    Tb* GetObjB() { return this->objB; }

    /// 获取 contact coordinate system, expressed in absolute frame.
    /// This represents the 'main' reference of the link: reaction forces
    /// are expressed in this coordinate system. Its origin is point P2.
    /// (It is the coordinate system of the contact plane and normal)
    MotionCoordsys<> GetContactCoords() const {
        MotionCoordsys<> mcsys;
        MotionQuaternion<> mrot = this->contact_plane.Get_A_quaternion();
        mcsys.rot.Set(mrot.e0(), mrot.e1(), mrot.e2(), mrot.e3());
        mcsys.pos = this->p2;
        return mcsys;
    }

    /// 返回 pointer to a contained 3x3 matrix representing the UV and normal
    /// directions of the contact. In detail, the X versor (the 1s column of the
    /// matrix) represents the direction of the contact normal.
    const MotionMatrix33<>& GetContactPlane() const { return contact_plane; }

    /// 获取 contact point 1, in absolute coordinates
    const MotionVector<>& GetContactP1() const { return p1; }

    /// 获取 contact point 2, in absolute coordinates
    const MotionVector<>& GetContactP2() const { return p2; }

    /// Force application points may differ from geometric surface witnesses.
    /// The default preserves the NSC and legacy SMC surface-point contract.
    virtual MotionVector<> GetContactForceApplicationPointA() const { return p1; }
    virtual MotionVector<> GetContactForceApplicationPointB() const { return p2; }

    /// 获取 contact normal, in absolute coordinates
    const MotionVector<>& GetContactNormal() const { return normal; }

    /// 获取 contact distance
    double GetContactDistance() const { return norm_dist; }

    /// 获取 effective radius of curvature.
    double GetEffectiveCurvatureRadius() const { return eff_radius; }

    /// Get the 接触力, if computed, in contact coordinate system
    virtual MotionVector<> GetContactForce() const { return MotionVector<>(0); }

    //
    // UPDATING FUNCTIONS
    //

    virtual void ContIntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) {}

    virtual void ContIntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) {}

    virtual void ContIntLoadResidual_CqL(const unsigned int off_L,    ///< offset in L multipliers
                                         MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*Cq'*L
                                         const MotionVectorDynamic<>& L,  ///< the L vector
                                         const double c               ///< a scaling factor
                                         ) {}

    virtual void ContIntLoadConstraint_C(const unsigned int off_L,  ///< offset in Qc residual
                                         MotionVectorDynamic<>& Qc,     ///< result: the Qc residual, Qc += c*C
                                         const double c,            ///< a scaling factor
                                         bool do_clamp,             ///< apply clamping to c*C?
                                         double recovery_clamp      ///< value for min/max clamping of c*C
                                         ) {}

    virtual void ContIntLoadResidual_F(MotionVectorDynamic<>& R, const double c) {}

    virtual void ContInjectKRMmatrices(MotionSystemDescriptor& mdescriptor) {}

    virtual void ContKRMmatricesLoad(double Kfactor, double Rfactor) {}

    virtual void ContIntToDescriptor(const unsigned int off_L,    ///< offset in L, Qc
                                     const MotionVectorDynamic<>& L,  ///< the L vector
                                     const MotionVectorDynamic<>& Qc  ///< the Qc vector
                                     ) {}

    virtual void ContIntFromDescriptor(const unsigned int off_L,  ///< offset in L
                                       MotionVectorDynamic<>& L       ///< the L vector
                                       ) {}

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) {}

    virtual void ConstraintsBiReset() {}

    virtual void ConstraintsBiLoad_C(double factor = 1., double recovery_clamp = 0.1, bool do_clamp = false) {}

    virtual void ConstraintsFetch_react(double factor) {}
};

}  // end namespace motion

#endif
