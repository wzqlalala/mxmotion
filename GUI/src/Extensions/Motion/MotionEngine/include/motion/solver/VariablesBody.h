#ifndef MOTION_VARIABLESBODY_H
#define MOTION_VARIABLESBODY_H

#include "motion/core/Matrix33.h"
#include "motion/solver/Variables.h"

namespace motion {

/// Specialized class for representing a 6-DOF item for a system, that is a 3D rigid body, with mass matrix and
/// associate variables (a 6 element vector, ex.speed) This is an abstract class, specialized for example in
/// MotionVariablesBodyOwnMass and MotionVariablesBodySharedMass.

class MotionApi MotionVariablesBody : public MotionVariables {

  private:
    void* user_data;

  public:
    MotionVariablesBody() : MotionVariables(6), user_data(NULL) {}
    virtual ~MotionVariablesBody() {}

    /// Assignment operator: copy from other object
    MotionVariablesBody& operator=(const MotionVariablesBody& other);

    /// 获取 mass associated with translation of body
    virtual double GetBodyMass() const = 0;

    /// Access the 3x3 inertia matrix
    virtual MotionMatrix33<>& GetBodyInertia() = 0;
    virtual const MotionMatrix33<>& GetBodyInertia() const = 0;

    /// Access the 3x3 inertia matrix inverted
    virtual MotionMatrix33<>& GetBodyInvInertia() = 0;
    virtual const MotionMatrix33<>& GetBodyInvInertia() const = 0;

    /// The number of scalar variables in the vector qb (dof=degrees of freedom)
    virtual int Get_ndof() const override { return 6; }

    void* GetUserData() { return this->user_data; }
    void SetUserData(void* mdata) { this->user_data = mdata; }
};

}  // end namespace motion

#endif
