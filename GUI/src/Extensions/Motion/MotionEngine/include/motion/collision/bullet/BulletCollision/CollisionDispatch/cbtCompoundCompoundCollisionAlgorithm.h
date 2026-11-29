#ifndef BT_COMPOUND_COMPOUND_COLLISION_ALGORITHM_H
#define BT_COMPOUND_COMPOUND_COLLISION_ALGORITHM_H

#include "cbtCompoundCollisionAlgorithm.h"

#include "BulletCollision/CollisionDispatch/cbtActivatingCollisionAlgorithm.h"
#include "BulletCollision/BroadphaseCollision/cbtDispatcher.h"
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseInterface.h"

#include "BulletCollision/NarrowPhaseCollision/cbtPersistentManifold.h"
class cbtDispatcher;
#include "BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h"
#include "BulletCollision/CollisionDispatch/cbtCollisionCreateFunc.h"
#include "LinearMath/cbtAlignedObjectArray.h"
#include "BulletCollision/CollisionDispatch/cbtHashedSimplePairCache.h"
class cbtDispatcher;
class cbtCollisionObject;

class cbtCollisionShape;

extern cbtShapePairCallback gCompoundCompoundChildShapePairCallback;

/// cbtCompoundCompoundCollisionAlgorithm  supports collision between two cbtCompoundCollisionShape shapes
class cbtCompoundCompoundCollisionAlgorithm : public cbtCompoundCollisionAlgorithm
{
	class cbtHashedSimplePairCache* m_childCollisionAlgorithmCache;
	cbtSimplePairArray m_removePairs;

	int m_compoundShapeRevision0;  //to keep track of changes, so that childAlgorithm array can be updated
	int m_compoundShapeRevision1;

	void removeChildAlgorithms();

	//	void	preallocateChildAlgorithms(const cbtCollisionObjectWrapper* body0Wrap,const cbtCollisionObjectWrapper* body1Wrap);

public:
	cbtCompoundCompoundCollisionAlgorithm(const cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap, bool isSwapped);

	virtual ~cbtCompoundCompoundCollisionAlgorithm();

	virtual void processCollision(const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut);

	cbtScalar calculateTimeOfImpact(cbtCollisionObject* body0, cbtCollisionObject* body1, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut);

	virtual void getAllContactManifolds(cbtManifoldArray& manifoldArray);

	struct CreateFunc : public cbtCollisionAlgorithmCreateFunc
	{
		virtual cbtCollisionAlgorithm* CreateCollisionAlgorithm(cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap)
		{
			void* mem = ci.m_dispatcher1->allocateCollisionAlgorithm(sizeof(cbtCompoundCompoundCollisionAlgorithm));
			return new (mem) cbtCompoundCompoundCollisionAlgorithm(ci, body0Wrap, body1Wrap, false);
		}
	};

	struct SwappedCreateFunc : public cbtCollisionAlgorithmCreateFunc
	{
		virtual cbtCollisionAlgorithm* CreateCollisionAlgorithm(cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap)
		{
			void* mem = ci.m_dispatcher1->allocateCollisionAlgorithm(sizeof(cbtCompoundCompoundCollisionAlgorithm));
			return new (mem) cbtCompoundCompoundCollisionAlgorithm(ci, body0Wrap, body1Wrap, true);
		}
	};
};

#endif  //BT_COMPOUND_COMPOUND_COLLISION_ALGORITHM_H
