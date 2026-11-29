#ifndef __BT_ACTIVATING_COLLISION_ALGORITHM_H
#define __BT_ACTIVATING_COLLISION_ALGORITHM_H

#include "BulletCollision/BroadphaseCollision/cbtCollisionAlgorithm.h"

///This class is not enabled yet (work-in-progress) to more aggressively activate objects.
class cbtActivatingCollisionAlgorithm : public cbtCollisionAlgorithm
{
	//	cbtCollisionObject* m_colObj0;
	//	cbtCollisionObject* m_colObj1;

protected:
	cbtActivatingCollisionAlgorithm(const cbtCollisionAlgorithmConstructionInfo& ci);

	cbtActivatingCollisionAlgorithm(const cbtCollisionAlgorithmConstructionInfo& ci, const cbtCollisionObjectWrapper* body0Wrap, const cbtCollisionObjectWrapper* body1Wrap);

public:
	virtual ~cbtActivatingCollisionAlgorithm();
};
#endif  //__BT_ACTIVATING_COLLISION_ALGORITHM_H
