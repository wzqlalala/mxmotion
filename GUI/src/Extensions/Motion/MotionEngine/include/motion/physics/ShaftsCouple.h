#ifndef MOTION_SHAFTSCOUPLE_H
#define MOTION_SHAFTSCOUPLE_H

#include "motion/physics/Shaft.h"

namespace motion {

/// 基类 for defining constraints between a couple of two one-degree-of-freedom
/// parts; i.e., shafts that can be used to build 1D models of powertrains.

class MotionApi MotionShaftsCouple : public MotionPhysicsItem {

  protected:
    MotionShaft* shaft1;  ///< first shaft
    MotionShaft* shaft2;  ///< second shaft

  public:
    MotionShaftsCouple() : shaft1(nullptr), shaft2(nullptr) {}
    MotionShaftsCouple(const MotionShaftsCouple& other) : MotionPhysicsItem(other) {}
    ~MotionShaftsCouple() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsCouple* Clone() const override { return new MotionShaftsCouple(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() { return 2; }

    /// Use this function after gear creation, to initialize it, given two shafts to join.
    /// Each shaft must belong to the same MotionSystem.
    /// 派生类es might overload this (here, basically it only sets the two pointers)
    virtual bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first  shaft to join
                            std::shared_ptr<MotionShaft>
                                mshaft2  ///< second shaft to join
                            ) {
        MotionShaft* mm1 = mshaft1.get();
        MotionShaft* mm2 = mshaft2.get();
        assert(mm1 && mm2);
        assert(mm1 != mm2);
        assert(mm1->GetSystem() == mm2->GetSystem());
        shaft1 = mm1;
        shaft2 = mm2;
        SetSystem(shaft1->GetSystem());
        return true;
    }

    /// 获取 first (input) shaft
    MotionShaft* GetShaft1() { return shaft1; }
    /// 获取 second (output) shaft
    MotionShaft* GetShaft2() { return shaft2; }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 1st axis.
    /// Children classes might overload this.
    virtual double GetTorqueReactionOn1() const { return 0; }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 2nd axis.
    /// Children classes might overload this.
    virtual double GetTorqueReactionOn2() const { return 0; }

    /// 获取 actual relative angle in terms of phase of shaft 1 respect to 2.
    double GetRelativeRotation() const { return (this->shaft1->GetPos() - this->shaft2->GetPos()); }
    /// 获取 actual relative speed in terms of speed of shaft 1 respect to 2.
    double GetRelativeRotation_dt() const { return (this->shaft1->GetPos_dt() - this->shaft2->GetPos_dt()); }
    /// 获取 actual relative acceleration in terms of speed of shaft 1 respect to 2.
    double GetRelativeRotation_dtdt() const { return (this->shaft1->GetPos_dtdt() - this->shaft2->GetPos_dtdt()); }

    //
    // SERIALIZATION
    //

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override {
        // version number
        marchive.VersionWrite<MotionShaftsCouple>();

        // serialize parent class
        MotionPhysicsItem::ArchiveOUT(marchive);

        // serialize all member data:
        // marchive << MOTION_NVP(shaft1);  //***TODO*** serialize, with shared ptr
        // marchive << MOTION_NVP(shaft2);  //***TODO*** serialize, with shared ptr
    }

    /// Method to allow de serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override {
        // version number
        /*int version =*/ marchive.VersionRead<MotionShaftsCouple>();

        // deserialize parent class:
        MotionPhysicsItem::ArchiveIN(marchive);

        // deserialize all member data:
        // marchive >> MOTION_NVP(shaft1);  //***TODO*** serialize, with shared ptr
        // marchive >> MOTION_NVP(shaft2);  //***TODO*** serialize, with shared ptr
    }
};

MOTION_CLASS_VERSION(MotionShaftsCouple,0)

}  // end namespace motion

#endif
