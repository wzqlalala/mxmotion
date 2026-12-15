#ifndef MOTION_LOADCONTAINER_H
#define MOTION_LOADCONTAINER_H

#include "motion/physics/Load.h"
#include "motion/physics/PhysicsItem.h"

namespace motion {

/// A container of MotionLoad objects. This container can be added to a MotionSystem.
/// One usually create one or more MotionLoad objects acting on a MotionLoadable items (e.g. FEA elements), add them to this
/// container, then  the container is added to a MotionSystem.
class MotionApi MotionLoadContainer : public MotionPhysicsItem {
  public:
    MotionLoadContainer() {}
    MotionLoadContainer(const MotionLoadContainer& other);
    ~MotionLoadContainer() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadContainer* Clone() const override { return new MotionLoadContainer(*this); }

    /// 添加 load to the container list of loads
    void Add(std::shared_ptr<MotionLoadBase> newload);

    /// Direct access to the load vector.
    std::vector<std::shared_ptr<MotionLoadBase> >& GetLoadList() { return loadlist; }

    /// 返回 number of loads in this container.
    size_t GetNumLoads() const { return loadlist.size(); }

    virtual void Setup() override {}

    virtual void Update(double mytime, bool update_assets = true) override;

    virtual void IntLoadResidual_F(const unsigned int off,  ///< offset in R residual
                                   MotionVectorDynamic<>& R,    ///< result: the R residual, R += c*F
                                   const double c           ///< a scaling factor
                                   ) override;

    virtual void IntLoadResidual_Mv(const unsigned int off,      ///< offset in R residual
                                   MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*v
                                   const MotionVectorDynamic<>& w,  ///< the w vector
                                   const double c               ///< a scaling factor
                                   ) override;

    /// Tell to a system descriptor that there are items of type
    /// MotionKblock in this object (for further passing it to a solver)
    /// Basically does nothing, but maybe that inherited classes may specialize this.
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override;

    /// Adds the current stiffness K and damping R and mass M matrices in encapsulated
    /// MotionKblock item(s), if any. The K, R, M matrices are added with scaling
    /// values Kfactor, Rfactor, Mfactor.
    /// NOTE: signs are flipped respect to the MotionTimestepper dF/dx terms:  K = -dF/dq, R = -dF/dv
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::vector<std::shared_ptr<MotionLoadBase> > loadlist;
};

MOTION_CLASS_VERSION(MotionLoadContainer,0)

}  // end namespace motion

#endif
