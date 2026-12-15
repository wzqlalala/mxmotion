#ifndef BT_COLLISION_DISPATCHER_MT_H
#define BT_COLLISION_DISPATCHER_MT_H

#include "BulletCollision/CollisionDispatch/cbtCollisionDispatcher.h"
#include "LinearMath/cbtThreads.h"

class cbtCollisionDispatcherMt : public cbtCollisionDispatcher
{
public:
	cbtCollisionDispatcherMt(cbtCollisionConfiguration* config, int grainSize = 40);

	virtual cbtPersistentManifold* getNewManifold(const cbtCollisionObject* body0, const cbtCollisionObject* body1) BT_OVERRIDE;
	virtual void releaseManifold(cbtPersistentManifold* manifold) BT_OVERRIDE;

	virtual void dispatchAllCollisionPairs(cbtOverlappingPairCache* pairCache, const cbtDispatcherInfo& info, cbtDispatcher* dispatcher) BT_OVERRIDE;

protected:
	bool m_batchUpdating;
	int m_grainSize;
};

#endif  //BT_COLLISION_DISPATCHER_MT_H
