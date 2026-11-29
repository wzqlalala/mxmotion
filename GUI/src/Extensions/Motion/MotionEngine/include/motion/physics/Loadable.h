#ifndef MOTION_LOADABLE_H
#define MOTION_LOADABLE_H

#include "motion/core/Matrix.h"
#include "motion/core/Vector.h"
#include "motion/solver/Variables.h"

namespace motion {

// Forward decl.
class MotionState;
class MotionStateDelta;

/// Interface for objects that can be subject to loads (forces)
/// Forces can be distributed on UV surfaces, or lines, etc.,so
/// look also the more detailed children classes.

class MotionApi MotionLoadable {
  public:
    virtual ~MotionLoadable() {}

    /// 获取 number of DOFs affected by this element (position part)
    virtual int LoadableGet_ndof_x() = 0;

    /// 获取 number of DOFs affected by this element (speed part)
    virtual int LoadableGet_ndof_w() = 0;

    /// Gets all the DOFs packed in a single vector (position part)
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) = 0;

    /// Gets all the DOFs packed in a single vector (speed part)
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) = 0;

    /// Increment all DOFs using a delta. Default is sum, but may override if 
    /// ndof_x is different than ndof_w, for example with rotation quaternions and angular w vel.
    /// This could be invoked, for example, by the BDF differentiation that computes the jacobians.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                   MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   const MotionStateDelta& Dv) = 0;


    /// Number of coordinates in the interpolated field (e.g., 3 for a tetrahedron, 1 for a thermal problem, etc.).
    virtual int Get_field_ncoords() = 0;

    /// 获取 number of DOFs sub-blocks (e.g., 1 for a body, 4 for a tetrahedron, etc.).
    virtual int GetSubBlocks() = 0;

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) = 0;

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) = 0;

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const = 0;

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) = 0;
};

/// Interface for objects that can be subject to volume loads,
/// distributed along UVW coordinates of the object.
/// For instance finite elements like 3D bricks, ex.for gravitational loads.

class MotionApi MotionLoadableUVW : virtual public MotionLoadable {
  public:
    virtual ~MotionLoadableUVW() {}

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V,W coordinates of the volume, each ranging in [-1..+1], except if IsTetrahedronIntegrationNeeded() true or IsTrianglePrismIntegrationNeeded() true.
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in volume
                           const double V,              ///< parametric coordinate in volume
                           const double W,              ///< parametric coordinate in volume
                           MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here, maybe with offset block_offset
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is = n.field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) = 0;

    /// This can be useful for loadable objects that has some density property, so it can be
    /// accessed by MotionLoaderVolumeGravity. Return 0 if the element/nodes does not support xyz gravity.
    virtual double GetDensity() = 0;

    /// If true, use quadrature over u,v,w in [0..1] range as tetrahedron volumetric coords (with z=1-u-v-w)
    /// otherwise use default quadrature over u,v,w in [-1..+1] as box isoparametric coords.
    virtual bool IsTetrahedronIntegrationNeeded() { return false; }

	/// If true, use quadrature over u,v  in [0..1] range as triangle natural coords (with z=1-u-v), and use linear quadrature over w in [-1..+1],
    /// otherwise use default quadrature over u,v,w in [-1..+1] as box isoparametric coords.
    virtual bool IsTrianglePrismIntegrationNeeded() { return false; }

};

/// Interface for objects that can be subject to area loads,
/// distributed along UV coordinates of the object.
/// For instance finite elements like shells, ex.for applied pressure.

class MotionApi MotionLoadableUV : virtual public MotionLoadable {
  public:
    virtual ~MotionLoadableUV() {}

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V coordinates of the surface, each ranging in [-1..+1], except if IsTriangleIntegrationNeeded() true.
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in surface
                           const double V,              ///< parametric coordinate in surface
                           MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) = 0;

    /// 获取 normal to the surface at the parametric coordinate u,v.
    /// Normal must be considered pointing outside in case the surface is a boundary to a volume.
    virtual MotionVector<> ComputeNormal(const double U, const double V) = 0;

    /// If true, use quadrature over u,v in [0..1] range as triangle area coords (with z=1-u-v)
    /// otherwise use default quadrature over u,v in [-1..+1] as rectangular isoparametric coords.
    virtual bool IsTriangleIntegrationNeeded() { return false; }
};

/// Interface for objects that can be subject to line loads,
/// distributed along U coordinate of the object.
/// For instance finite elements like beams.

class MotionApi MotionLoadableU : virtual public MotionLoadable {
  public:
    virtual ~MotionLoadableU() {}

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U coordinate of the line, ranging in [-1..+1].
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in line
                           MotionVectorDynamic<>& Qi,       ///< Return result of Q = N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) = 0;
};

}  // end namespace motion

#endif
