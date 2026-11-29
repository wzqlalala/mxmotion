#ifndef BT_COLLISION_ALGORITHM_H
#define BT_COLLISION_ALGORITHM_H

#include "LinearMath/cbtScalar.h"
#include "LinearMath/cbtAlignedObjectArray.h"

struct cbtBroadphaseProxy;
class cbtDispatcher;
class cbtManifoldResult;
class cbtCollisionObject;
struct cbtCollisionObjectWrapper;
struct cbtDispatcherInfo;
class cbtPersistentManifold;

typedef cbtAlignedObjectArray<cbtPersistentManifold*> cbtManifoldArray;

struct cbtCollisionAlgorithmConstructionInfo
{
	cbtCollisionAlgorithmConstructionInfo()
		: m_dispatcher1(0),
		  m_manifold(0)
	{
	}
	cbtCollisionAlgorithmConstructionInfo(cbtDispatcher* dispatcher, int temp)
		: m_dispatcher1(dispatcher)
	{
		(void)temp;
	}

	cbtDispatcher* m_dispatcher1;
	cbtPersistentManifold* m_manifold;

	//	int	getDispatcherId();
};

///cbtCollisionAlgorithm is an collision interface that is compatible with the Broadphase and cbtDispatcher.
///It is persistent over frames
class cbtCollisionAlgorithm
{
protected:
	cbtDispatcher* m_dispatcher;

protected:
	//	int	getDispatcherId();

public:
	cbtCollisionAlgorithm(){};

	cbtCollisionAlgorithm(const cbtCollisionAlgorithmConstructionInfo& ci);

	virtual ~cbtCollisionAlgorithm(){};

	virtual void processCollision(const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut) = 0;

	virtual cbtScalar calculateTimeOfImpact(cbtCollisionObject* body0, cbtCollisionObject* body1, const cbtDispatcherInfo& dispatchInfo, cbtManifoldResult* resultOut) = 0;

	virtual void getAllContactManifolds(cbtManifoldArray& manifoldArray) = 0;
};

#endif  //BT_COLLISION_ALGORITHM_H
