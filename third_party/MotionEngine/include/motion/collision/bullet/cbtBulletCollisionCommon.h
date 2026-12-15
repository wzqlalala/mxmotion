#ifndef BULLET_COLLISION_COMMON_H
#define BULLET_COLLISION_COMMON_H

///Common headerfile includes for Bullet Collision Detection

///Bullet's cbtCollisionWorld and cbtCollisionObject definitions
#include "BulletCollision/CollisionDispatch/cbtCollisionWorld.h"
#include "BulletCollision/CollisionDispatch/cbtCollisionObject.h"

///Collision Shapes
#include "BulletCollision/CollisionShapes/cbtBoxShape.h"
#include "BulletCollision/CollisionShapes/cbtSphereShape.h"
#include "BulletCollision/CollisionShapes/cbtCapsuleShape.h"
#include "BulletCollision/CollisionShapes/cbtCylinderShape.h"
#include "BulletCollision/CollisionShapes/cbtCylindricalShellShape.h"  /* ***MOTION*** */
#include "BulletCollision/CollisionShapes/cbtConeShape.h"
#include "BulletCollision/CollisionShapes/cbtStaticPlaneShape.h"
#include "BulletCollision/CollisionShapes/cbtConvexHullShape.h"
#include "BulletCollision/CollisionShapes/cbtTriangleMesh.h"
#include "BulletCollision/CollisionShapes/cbtConvexTriangleMeshShape.h"
#include "BulletCollision/CollisionShapes/cbtBvhTriangleMeshShape.h"
#include "BulletCollision/CollisionShapes/cbtScaledBvhTriangleMeshShape.h"
#include "BulletCollision/CollisionShapes/cbtTriangleMeshShape.h"
#include "BulletCollision/CollisionShapes/cbtTriangleIndexVertexArray.h"
#include "BulletCollision/CollisionShapes/cbtCompoundShape.h"
#include "BulletCollision/CollisionShapes/cbtTetrahedronShape.h"
#include "BulletCollision/CollisionShapes/cbtEmptyShape.h"
#include "BulletCollision/CollisionShapes/cbtMultiSphereShape.h"
#include "BulletCollision/CollisionShapes/cbtUniformScalingShape.h"

///Narrowphase Collision Detector
#include "BulletCollision/CollisionDispatch/cbtSphereSphereCollisionAlgorithm.h"

//#include "BulletCollision/CollisionDispatch/cbtSphereBoxCollisionAlgorithm.h"
#include "BulletCollision/CollisionDispatch/cbtDefaultCollisionConfiguration.h"

///Dispatching and generation of collision pairs (broadphase)
#include "BulletCollision/CollisionDispatch/cbtCollisionDispatcher.h"
#include "BulletCollision/BroadphaseCollision/cbtSimpleBroadphase.h"
#include "BulletCollision/BroadphaseCollision/cbtAxisSweep3.h"
#include "BulletCollision/BroadphaseCollision/cbtDbvtBroadphase.h"

///Math library & Utils
#include "LinearMath/cbtQuaternion.h"
#include "LinearMath/cbtTransform.h"
#include "LinearMath/cbtDefaultMotionState.h"
#include "LinearMath/cbtQuickprof.h"
#include "LinearMath/cbtIDebugDraw.h"
#include "LinearMath/cbtSerializer.h"

#endif  //BULLET_COLLISION_COMMON_H
