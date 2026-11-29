#ifndef MOTION_PARTICLEEMITTER_H
#define MOTION_PARTICLEEMITTER_H

#include "motion/particles/RandomShapeCreator.h"
#include "motion/particles/RandomParticlePosition.h"
#include "motion/particles/RandomParticleAlignment.h"
#include "motion/particles/RandomParticleVelocity.h"

#include "motion/core/Mathematics.h"
#include "motion/core/Vector.h"
#include "motion/core/Matrix.h"
#include "motion/core/Distribution.h"
#include "motion/physics/System.h"

namespace motion {

/// \brief Namespace for classes that generate flows of 粒子s.
/// Namespace for helper classes that build a system for generating
/// flows of 粒子s. This system heavily relies on statistical
/// approaches, for example positions, rotations, shapes of 粒子s
/// can be generated according to statistical distributions.
namespace particlefactory {

/// Class for emitters of 粒子s, with random positions,
/// rotations, and random shapes. You can setup a variety of
/// different emitters by assembling different types of
/// items inherited by classes like MotionRandomShapeCreator,
/// MotionRandomParticlePosition, etc.
class MotionParticleEmitter {
  public:
    enum eChFlowMode {
        FLOW_PARTICLESPERSECOND,
        FLOW_MASSPERSECOND,
    };

    MotionParticleEmitter()
        : flow_mode(FLOW_PARTICLESPERSECOND),
          particles_per_second(100),
          mass_per_second(1),
          creation_callback(nullptr),
          use_particle_reservoir(false),
          use_mass_reservoir(false),
          particle_reservoir(1000),
          mass_reservoir(1),
          created_particles(0),
          created_mass(0),
          off_mass(0),
          off_count(0),
          inherit_owner_speed(true),
          jitter_declustering(true) {
        // defaults:
        particle_creator = motion_types::make_shared<MotionRandomShapeCreatorSpheres>();
        particle_positioner = motion_types::make_shared<MotionRandomParticlePositionRectangleOutlet>();
        particle_aligner = motion_types::make_shared<MotionRandomParticleAlignmentUniform>();
        particle_velocity = motion_types::make_shared<MotionRandomParticleVelocity>();
        particle_angular_velocity = motion_types::make_shared<MotionRandomParticleVelocity>();
    }

    /// Function that creates random 粒子s with random shape, position
    /// and alignment each time it is called.
    /// Typically, one calls this function once per timestep.
    void EmitParticles(MotionSystem& msystem, double mdt, MotionFrameMoving<> pre_transform = MotionFrameMoving<>() ) {
        double done_particles_per_step = this->off_count;
        double done_mass_per_step = this->off_mass;

        double particles_per_step = mdt * particles_per_second;
        double mass_per_step = mdt * mass_per_second;

        // Loop for creating 粒子s at the timestep. Note that
        // it would run forever, if there were no returns when flow amount is reached.
        while (true) {
            if ((use_particle_reservoir) && (this->particle_reservoir <= 0))
                return;

            if ((use_mass_reservoir) && (this->mass_reservoir <= 0))
                return;

            // Flow control: break cycle when done
            // enough 粒子s, even with non-integer cases
            if (this->flow_mode == FLOW_PARTICLESPERSECOND) {
                if (done_particles_per_step > particles_per_step) {
                    this->off_count = done_particles_per_step - particles_per_step;
                    return;
                }
            }
            if (this->flow_mode == FLOW_MASSPERSECOND) {
                if (done_mass_per_step > mass_per_step) {
                    this->off_mass = done_mass_per_step - mass_per_step;
                    return;
                }
            }

            //
            // Create the 粒子
            //

            // 1) compute 
            // Random position 
            MotionCoordsys<> mcoords;
            mcoords.pos = particle_positioner->RandomPosition();

            // 2) 
            // Random alignment
            mcoords.rot = particle_aligner->RandomAlignment();
  
            // transform if pre_transform is used 
            MotionCoordsys<> mcoords_abs;
            mcoords_abs = mcoords >> pre_transform.GetCoord(); 

            // 3)
            // Random creation of 粒子
            std::shared_ptr<MotionBody> mbody = particle_creator->RandomGenerateAndCallbacks(mcoords_abs);

            // 4) 
            // Random velocity and angular speed
            MotionVector<> mv_loc = particle_velocity->RandomVelocity();
            MotionVector<> mw_loc = particle_angular_velocity->RandomVelocity();
            
            MotionVector<> mv_abs; 
            MotionVector<> mw_abs; 
            MotionVector<> jitter;

            // in case everything is transformed 
            if (inherit_owner_speed) {
                mv_abs = pre_transform.PointSpeedLocalToParent(mcoords.pos, mv_loc);
                mw_abs = pre_transform.TransformDirectionLocalToParent(mw_loc) + pre_transform.GetWvel_par();
            }else {
                mv_abs = pre_transform.TransformDirectionLocalToParent(mv_loc);
                mw_abs = pre_transform.TransformDirectionLocalToParent(mw_loc);
            }
            mbody->SetPos_dt(mv_abs);
            mbody->SetWvel_par(mw_abs);

            if (this->jitter_declustering) {
                // jitter term: high speed jet clustering
                jitter  = (MotionRandom() * mdt) * mv_abs; 
                // jitter term: moving source
                jitter -= (MotionRandom() * mdt) * pre_transform.PointSpeedLocalToParent(mcoords.pos, VNULL);
                mbody->Move(jitter);
            }    

            msystem.AddBatch(mbody);  // the Add() alone woud not be thread safe if called from items inserted in system's lists

            if (this->creation_callback)
                this->creation_callback->OnAddBody(mbody, mcoords_abs, *particle_creator.get());

            this->particle_reservoir -= 1;
            this->mass_reservoir -= mbody->GetMass();

            this->created_particles += 1;
            this->created_mass += mbody->GetMass();

            // Increment counters for flow control
            done_particles_per_step += 1;
            done_mass_per_step += mbody->GetMass();
        }
    }

    /// Pass an object from a MotionPostCreationCallback-inherited class if you want to
    /// set additional stuff on each created 粒子 (ex.set some random asset, set some random material, or such)
    void RegisterAddBodyCallback(std::shared_ptr<MotionRandomShapeCreator::AddBodyCallback> callback) { creation_callback = callback; }

    /// Set the 粒子 creator, that is an object whose class is
    /// inherited from MotionRandomShapeCreator
    void SetParticleCreator(std::shared_ptr<MotionRandomShapeCreator> mc) { particle_creator = mc; }

    /// Set the 粒子 positioner, that generates different positions for each 粒子
    void SetParticlePositioner(std::shared_ptr<MotionRandomParticlePosition> mc) { particle_positioner = mc; }

    /// Set the 粒子 aligner, that generates different rotations for each 粒子
    void SetParticleAligner(std::shared_ptr<MotionRandomParticleAlignment> mc) { particle_aligner = mc; }

    /// Set the generator of 粒子 velocities, that generates different initial speed for each 粒子
    void SetParticleVelocity(std::shared_ptr<MotionRandomParticleVelocity> mc) { particle_velocity = mc; }

    /// Set the generator of angular velocities, for different initial angular velocity for each 粒子
    void SetParticleAngularVelocity(std::shared_ptr<MotionRandomParticleVelocity> mc) { particle_angular_velocity = mc; }

    /// define a flow rate measured as n.of 粒子s per second [part/s], as by default
    /// or a flow rate measured as kg per second  [kg/s].
    /// Then, use ParticlesPerSecond() or MassPerSecond() to tune the flow.
    void SetFlowControlMode(eChFlowMode mymode) {
        this->flow_mode = mymode;
        this->off_count = 0;
        this->off_mass = 0;
    }
    /// Report if flow rate is measured as [part/s] or [kg/s].
    eChFlowMode GetFlowControlMode() { return this->flow_mode; }

    /// Access the flow rate, measured as n.of 粒子s per second [part/s].
    /// This is meaningful only if in
    double& ParticlesPerSecond() { return particles_per_second; }

    /// Access the flow rate, measured as kg per second  [kg/s].
    double& MassPerSecond() { return mass_per_second; }

    /// Turn on this to limit on max amount of 粒子s.
    void SetUseParticleReservoir(bool ml) { this->use_particle_reservoir = ml; }

    /// Turn on this to limit on max mass of 粒子s.
    void SetUseMassReservoir(bool ml) { this->use_mass_reservoir = ml; }

    /// Access the max number of 粒子s to create - after this goes to 0, the creation stops.
    /// Remember to turn on this limit with SetLimitParticleAmount()
    int& ParticleReservoirAmount() { return particle_reservoir; }

    /// Access the max mass of 粒子s to create - after this goes to 0, the creation stops.
    /// Remember to turn on this limit with SetLimitMassAmount()
    double& MassReservoirAmount() { return mass_reservoir; }

    /// Get the total amount of created 粒子s
    int GetTotCreatedParticles() { return created_particles; }

    /// Get the total mass of created 粒子s
    double GetTotCreatedMass() { return created_mass; }

    /// Turn on this to have the 粒子s 'inherit' the speed of the owner body in pre_transform.
    void SetInheritSpeed(bool mi) { this->inherit_owner_speed = mi; }

    /// Turn on this to avoid quantization if generating from an object that has high speed 
    /// in pre_transform (so avoids clusters in jets of 粒子s).
    void SetJitterDeclustering(bool mj) { this->jitter_declustering = mj; }

  private:
    eChFlowMode flow_mode;
    double particles_per_second;
    double mass_per_second;

    std::shared_ptr<MotionRandomShapeCreator> particle_creator;
    std::shared_ptr<MotionRandomParticlePosition> particle_positioner;
    std::shared_ptr<MotionRandomParticleAlignment> particle_aligner;
    std::shared_ptr<MotionRandomParticleVelocity> particle_velocity;
    std::shared_ptr<MotionRandomParticleVelocity> particle_angular_velocity;

    std::shared_ptr<MotionRandomShapeCreator::AddBodyCallback> creation_callback;

    int particle_reservoir;
    bool use_particle_reservoir;

    double mass_reservoir;
    bool use_mass_reservoir;

    int created_particles;
    double created_mass;

    double off_count;
    double off_mass;

    bool inherit_owner_speed;
    bool jitter_declustering;
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
