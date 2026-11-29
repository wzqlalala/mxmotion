#ifndef BT_SPHERE_SPHERE_COLLISION_ALGORITHM_H
#define BT_SPHERE_SPHERE_COLLISION_ALGORITHM_H

#include "cbtActivatingCollisionAlgorithm.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"
#include "BulletCollision/CollisionDispatch/cbtCollisionCreateFunc.h"
#include "cbtCollisionDispatcher.h"

class cbtPersistentManifold;

/// cbtSphereSphereCollisionAlgorithm  provides sphere-sphere 碰撞检测.
/// Other features are frame-coherency (persistent data) and collision response.
/// Also provides the most basic sample for custom/user cbtCollisionAlgorithm
class cbtSphereSphereCollisionAlgorithm : public cbtActivatingCollisionAlgorithm
{
	bool m_ownManifold;
	cbtPersistentManifold* m_manifoldPtr;

public:
	cbtSphereSphereCollisionAlgorithm(cbtPersistentManifold* mf, const cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* col0Wrap, const cbtCollisionObjectWrapper* col1Wrap);

	cbtSphereSphereCollisionAlgorithm(const cbtCollisionAlgorithmConstructionInfo& ci)
		: cbtActivatingCollisionAlgorithm(ci) {}

	virtual void processCollision(const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut);

	virtual cbtScalar calculateTimeOfImpact(cbtCollisionObject* body0, cbtCollisionObject* body1, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut);

	virtual void getAllContactManifolds(cbtManifoldArray& manifoldArray)
	{
		if (m_manifoldPtr && m_ownManifold)
		{
			manifoldArray.push_back(m_manifoldPtr);
		}
	}

	virtual ~cbtSphereSphereCollisionAlgorithm();

	struct CreateFunc : public cbtCollisionAlgorithmCreateFunc
	{
		virtual cbtCollisionAlgorithm* CreateCollisionAlgorithm(cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* col0Wrap, const cbtCollisionObjectWrapper* col1Wrap)
		{
			void* mem = ci.m_dispatcher1->allocateCollisionAlgorithm(sizeof(cbtSphereSphereCollisionAlgorithm));
			return new (mem) cbtSphereSphereCollisionAlgorithm(0, ci, col0Wrap, col1Wrap);
		}
	};
};

#endif  //BT_SPHERE_SPHERE_COLLISION_ALGORITHM_H
