#ifndef MOTION_FEEDER_H
#define MOTION_FEEDER_H

#include <cmath>
#include "motion/physics/Body.h"

namespace motion {



/// 类： feeders like vibrating bowls, conveyor belts. Respect to MotionConveyor, this 
/// provides a more versatile functionality, where the vibrating feeder can have whatever shape.
/// The trick is that the feeder part needs not to vibrate: this MotionFeeder simply modifies the
/// contact data between colliding parts and the part marked as feeder (which can be simply static)
/// so that a tangential velocity is imposed: the overall effect is like what happens for very high frequency
/// of vibration.

class MotionApi MotionFeeder : public MotionPhysicsItem {
  private:

    std::shared_ptr<MotionContactable> feeder;          ///< the feeder object, defining the surface of the vibrating feeder

  public:

    MotionFeeder();
    MotionFeeder(const MotionFeeder& other);
    ~MotionFeeder();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFeeder* Clone() const override { return new MotionFeeder(*this); }

    /// 设置 pointer to the parent MotionSystem() and
    /// also add to new collision system / remove from old coll.system
    //virtual void SetSystem(MotionSystem* m_system) override;


    /// 设置 feeder object, defining the surface of the vibrating feeder
    void SetFeederObject( std::shared_ptr<MotionContactable> mfeeder) { feeder = mfeeder; }
    /// 获取 feeder object, defining the surface of the vibrating feeder
    std::shared_ptr<MotionContactable> GetFeederObject() { return feeder; }

    MotionFrame<> reference;
    double v_x;
    double v_y;
    double v_z; 
    double w_x;
    double w_y; 
    double w_z;

    /// 设置 reference for the (virtual, not simulated) vibration of the feeder, in abs space, 
    /// and the eigenvector of the vibration mode as x,y,z,rx,ry,rz about that frame; the six values also define the max speed on that axis.
    void SetFeederVibration( MotionFrame<> mref, double mv_x, double mv_y, double mv_z, double mw_x, double mw_y, double mw_z) { 
        reference = mref;
        v_x = mv_x; 
        v_y = mv_y;
        v_z = mv_z;
        w_x = mw_x;
        w_y = mw_y;
        w_z = mw_z;
    }

    /// 获取 reference for the (virtual, not simulated) vibration of the feeder, in abs space
    void GetFeederVibration(MotionFrame<>& mref, double& mv_x, double& mv_y, double& mv_z, double& mw_x, double& mw_y, double& mw_z) {  
        mref = reference;
        mv_x = v_x; 
        mv_y = v_y;
        mv_z = v_z;
        mw_x = w_x;
        mw_y = w_y;
        mw_z = w_z;
    }



    //
    // STATE FUNCTIONS
    //

    /// Number of coordinates
    virtual int GetDOF() override { return 0; }
    /// Number of speed coordinates
    virtual int GetDOF_w() override { return 0; }
    /// 获取 number of scalar constraints. 
    virtual int GetDOC_c() override { return 0; }

    // Override/implement interfaces for global state vectors (see MotionPhysicsItem for details)

    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;


    //
    // UPDATE FUNCTIONS
    //

    /// Update all auxiliary data of the conveyor at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionFeeder,0)



}  // end namespace motion

#endif
