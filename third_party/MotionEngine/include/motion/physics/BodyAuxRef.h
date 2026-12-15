#ifndef MOTION_BODYAUXREF_H
#define MOTION_BODYAUXREF_H

#include "motion/physics/Body.h"

namespace motion {

/// 类： rigid bodies with an auxiliary reference frame.
/// Unlike MotionBody, where the COG frame is used as the reference frame, the
/// auxiliary reference frame of a MotionBodyAuxRef can be different from its
/// COG frame.  This specialization is provided for situations where it is more
/// convenient to specify collision shapes, visualization assets, and marker
/// positions with respect to a reference frame other than the COG frame.
/// Note that, because of the auxiliary reference, this type of rigid bodies
/// can be slightly less efficient than the base MotionBody object.
///
/// Additional information can be found in the @ref rigid_bodies manual page.

class MotionApi MotionBodyAuxRef : public MotionBody {

  private:
    MotionFrameMoving<> auxref_to_cog;  ///< auxiliary REF location, relative to COG，参考坐标系相对于质心坐标系的位置、姿态和运动信息
    MotionFrameMoving<> auxref_to_abs;  ///< auxiliary REF location, relative to abs coords (needs Update() )  参考坐标系相对于全局坐标系的位置、姿态和运动信息

  public:
    MotionBodyAuxRef(collision::MotionCollisionSystemType collision_type = collision::MotionCollisionSystemType::BULLET)
        : MotionBody(collision_type) {}
    MotionBodyAuxRef(std::shared_ptr<collision::MotionCollisionModel> new_coll_model) : MotionBody(new_coll_model) {}
    MotionBodyAuxRef(const MotionBodyAuxRef& other);
    ~MotionBodyAuxRef() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionBodyAuxRef* Clone() const override { return new MotionBodyAuxRef(*this); }

    /// 设置 auxiliary reference frame with respect to the absolute frame.
    /// This moves the entire body; the body COG is rigidly moved as well.
    void SetFrame_REF_to_abs(const MotionFrame<>& mfra);

    /// 获取 auxiliary reference frame with respect to the absolute frame.
    /// Note that, in general, this is different from GetFrame_COG_to_abs().
    virtual const MotionFrameMoving<>& GetFrame_REF_to_abs() const override { return auxref_to_abs; }

    /// 设置 COG frame with respect to the auxiliary reference frame.
    /// Note that this also moves the body absolute COG (the REF is fixed).
    /// The position of contained MotionMarker objects, if any, is not changed with respect
    /// to the reference.
    void SetFrame_COG_to_REF(const MotionFrame<>& mloc);

    /// 获取 COG frame with respect to the auxiliary reference frame.
    MotionFrame<> GetFrame_COG_to_REF() const { return auxref_to_cog.GetInverse(); }

    /// 设置 auxiliary reference frame with respect to the COG frame.
    /// Note that this does not move the body absolute COG (the COG is fixed).
    void SetFrame_REF_to_COG(const MotionFrame<>& mloc) { auxref_to_cog = mloc; }

    /// 获取 auxiliary reference frame with respect to the COG frame.
    const MotionFrame<>& GetFrame_REF_to_COG() const { return auxref_to_cog; }

    /// Update all auxiliary data of the 刚体 and of
    /// its children (markers, forces..)
    virtual void Update(bool update_assets = true) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};


MOTION_CLASS_VERSION(MotionBodyAuxRef,0)


}  // end namespace motion

#endif
